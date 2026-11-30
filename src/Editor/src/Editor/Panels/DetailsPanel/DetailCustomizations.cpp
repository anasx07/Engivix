// Force Rebuild DetailCustomizations
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/Panels/UIEditorPanel/UIEditorPanel.h"
#include "EngivixUI/Runtime/Widgets/Input/SSpinBox.h"
#include "DetailsPanel.h"
#include "DetailCustomizations.h"
#include "Editor/EditorUI.h"
#include "Editor/Viewport/SViewportWidget.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/AI/BehaviorTree.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Core/EnvironmentAtmosphereManager.h"

#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Core/Log.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SSlider.h"
#include "EngivixUI/Runtime/Widgets/Input/SColorPicker.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/NativeDialogs.h"
#include "EditorApp.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Layout/SExpandableSection.h"
#include "Editor/ContentBrowser/ContentBrowserCommon.h"
#include "Editor/ContentBrowser/SContentBrowser.h"
#include "Editor/UI/Widgets/SThumbnailPreview.h"
#include "Editor/UI/Widgets/SAssetDropTarget.h"
#include "Engivix/Core/AssetRegistry.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"

#include <filesystem>

namespace Engivix {

    constexpr float PropertyLabelWidth = 82.0f;

    template <typename Component, typename WidgetType = Engivix::UI::SNumberField>
    inline Engivix::UI::TDeclarativeBuilder<WidgetType> BindProperty(
        Engivix::UI::TDeclarativeBuilder<WidgetType> builder,
        const std::shared_ptr<Scene>& scene,
        entt::entity entity,
        float Component::* member,
        const std::function<void()>& onPostUpdate = nullptr)
    {
        using namespace Engivix::UI;
        if (scene && scene->GetRegistry().valid(entity)) {
            const auto& comp = scene->GetRegistry().get<Component>(entity);
            builder.widget->value(comp.*member);
            Component defaultComp{};
            builder.widget->defaultValue(defaultComp.*member);
            builder.widget->showResetToDefault(true);
            
            builder.widget->onValueChanged([scene, entity, member, onPostUpdate](float v) {
                if (scene && scene->GetRegistry().valid(entity)) {
                    auto compCopy = scene->GetRegistry().get<Component>(entity);
                    compCopy.*member = v;
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<Component>>(scene, entity, compCopy));
                    if (onPostUpdate) {
                        onPostUpdate();
                    }
                }
            });
        }
        return builder;
    }

    template <typename Component>
    inline Engivix::UI::TDeclarativeBuilder<Engivix::UI::SCheckbox> BindProperty(
        Engivix::UI::TDeclarativeBuilder<Engivix::UI::SCheckbox> builder,
        const std::shared_ptr<Scene>& scene,
        entt::entity entity,
        bool Component::* member,
        const std::function<void()>& onPostUpdate = nullptr)
    {
        using namespace Engivix::UI;
        if (scene && scene->GetRegistry().valid(entity)) {
            const auto& comp = scene->GetRegistry().get<Component>(entity);
            builder.widget->isChecked(comp.*member);
            
            builder.widget->onChanged([scene, entity, member, onPostUpdate](bool v) {
                if (scene && scene->GetRegistry().valid(entity)) {
                    auto compCopy = scene->GetRegistry().get<Component>(entity);
                    compCopy.*member = v;
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<Component>>(scene, entity, compCopy));
                    if (onPostUpdate) {
                        onPostUpdate();
                    }
                }
            });
        }
        return builder;
    }

    template <typename Component>
    inline Engivix::UI::TDeclarativeBuilder<Engivix::UI::SVectorInput> BindProperty(
        Engivix::UI::TDeclarativeBuilder<Engivix::UI::SVectorInput> builder,
        const std::shared_ptr<Scene>& scene,
        entt::entity entity,
        glm::vec3 Component::* member,
        const std::function<void()>& onPostUpdate = nullptr)
    {
        using namespace Engivix::UI;
        if (scene && scene->GetRegistry().valid(entity)) {
            const auto& comp = scene->GetRegistry().get<Component>(entity);
            glm::vec3 val = comp.*member;
            builder.widget->value(val);
            Component defaultComp{};
            builder.widget->defaultValue(defaultComp.*member);
            builder.widget->showResetToDefault(true);
            
            builder.widget->onValueChanged([scene, entity, member, onPostUpdate](const glm::vec3& v) {
                if (scene && scene->GetRegistry().valid(entity)) {
                    auto compCopy = scene->GetRegistry().get<Component>(entity);
                    compCopy.*member = v;
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<Component>>(scene, entity, compCopy));
                    if (onPostUpdate) {
                        onPostUpdate();
                    }
                }
            });
        }
        return builder;
    }

    template <typename Component>
    inline Engivix::UI::TDeclarativeBuilder<Engivix::UI::SNumberField> BindPropertyDegrees(
        Engivix::UI::TDeclarativeBuilder<Engivix::UI::SNumberField> builder,
        const std::shared_ptr<Scene>& scene,
        entt::entity entity,
        float Component::* member,
        const std::function<void()>& onPostUpdate = nullptr)
    {
        using namespace Engivix::UI;
        if (scene && scene->GetRegistry().valid(entity)) {
            const auto& comp = scene->GetRegistry().get<Component>(entity);
            builder.widget->value(glm::degrees(comp.*member));
            Component defaultComp{};
            builder.widget->defaultValue(glm::degrees(defaultComp.*member));
            builder.widget->showResetToDefault(true);
            
            builder.widget->onValueChanged([scene, entity, member, onPostUpdate](float v) {
                if (scene && scene->GetRegistry().valid(entity)) {
                    auto compCopy = scene->GetRegistry().get<Component>(entity);
                    compCopy.*member = glm::radians(v);
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<Component>>(scene, entity, compCopy));
                    if (onPostUpdate) {
                        onPostUpdate();
                    }
                }
            });
        }
        return builder;
    }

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
            m_lockIcon = SNew(SIcon).iconName("unlock").iconSize(11).color(editor::EditorColors::TextDisabled).widget;
            m_lockBtn = SNew(SButton).padding(2, 1).widthOverride(16.0f).heightOverride(16.0f)
                .content(m_lockIcon)
                .tooltip("When locked, all axis values scale together so the object maintains its proportions in all directions.")
                .onClicked([this]() {
                    m_isScaleLocked = !m_isScaleLocked;
                    if (m_lockIcon) {
                        m_lockIcon->iconName(m_isScaleLocked ? "lock" : "unlock", 11);
                        m_lockIcon->color(m_isScaleLocked ? glm::vec4(0.95f, 0.75f, 0.20f, 1.0f) : editor::EditorColors::TextDisabled);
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

    void MeshRendererCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<MeshRendererComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void SpriteRendererCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<SpriteRendererComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void DirectionalLightCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<DirectionalLightComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void PointLightCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<PointLightComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void CameraCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<CameraComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void Rigidbody2DCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<Rigidbody2DComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void CapsuleColliderCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<CapsuleColliderComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void BoxColliderCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<BoxColliderComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void SphereColliderCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<SphereColliderComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void RigidbodyCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<RigidbodyComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void NativeScriptCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<NativeScriptComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void SkySphereCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<SkySphereComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void PostProcessVolumeCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<PostProcessVolumeComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void ReflectionProbeCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<ReflectionProbeComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void UICustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<UIComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void MeshRendererCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<MeshRendererComponent>()) {
                    auto& mrc = entity.GetComponent<MeshRendererComponent>();
                    
            // --- Static Mesh Slot (Smart SAssetDropTarget) ---
            auto meshDropTarget = SNew(SAssetDropTarget)
                .allowedType(AssetType::Mesh)
                .asset(mrc.MeshData)
                .editor(editor)
                .slotName("Static Mesh")
                .onAssetChanged([entID, editor](AssetHandle newHandle, const std::string& /*path*/) {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        auto mrcComp = scene->GetRegistry().get<MeshRendererComponent>(entID);
                        mrcComp.MeshData = newHandle;
                        mrcComp.MeshCached = nullptr;
                        mrcComp.CachedMeshHandle = 0;
                        mrcComp.MeshCachedLoaded = false;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<MeshRendererComponent>>(scene, entID, mrcComp));
                        DetailsPanel::Refresh(editor);
                    }
                });

            auto staticMeshSection = SNew(SExpandableSection);
            staticMeshSection->title("Static Mesh")
                .expanded(true)
                .headerColor(glm::vec4{0.14f, 0.14f, 0.14f, 1.0f})
                .contentWidget(
                    SNew(SBox).padding(6, 4, 4, 4)[
                        SNew(SHorizontalBox).spacing(6)
                        + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text("Static Mesh").color(editor::EditorColors::TextSecondary)]
                        + hSlot().fill()[meshDropTarget]
                    ]
                );
            *detailsContent << vSlot().autoHeight()[staticMeshSection];

            // --- Material Section (Smart SAssetDropTarget - Multi-Slot / Submeshes) ---
            auto materialsBox = SNew(SVerticalBox).spacing(4);
            size_t numSlots = 1;
            if (mrc.MeshCached && !mrc.MeshCached->GetSubmeshes().empty()) {
                numSlots = std::max(mrc.Materials.size(), mrc.MeshCached->GetSubmeshes().size());
            } else if (mrc.Materials.size() > 1) {
                numSlots = mrc.Materials.size();
            }

            for (size_t slotIdx = 0; slotIdx < numSlots; ++slotIdx) {
                AssetHandle currentMat = mrc.GetMaterial(slotIdx);
                std::string slotLabel = "Element " + std::to_string(slotIdx);
                if (mrc.MeshCached && slotIdx < mrc.MeshCached->GetSubmeshes().size()) {
                    const auto& sub = mrc.MeshCached->GetSubmeshes()[slotIdx];
                    if (!sub.Name.empty()) {
                        slotLabel += " (" + sub.Name + ")";
                    }
                }

                auto matDropTarget = SNew(SAssetDropTarget)
                    .allowedType(AssetType::Material)
                    .asset(currentMat)
                    .editor(editor)
                    .slotName("Material " + slotLabel)
                    .onAssetChanged([entID, editor, slotIdx](AssetHandle newHandle, const std::string& /*path*/) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto mrcComp = scene->GetRegistry().get<MeshRendererComponent>(entID);
                            mrcComp.SetMaterial(slotIdx, newHandle);
                            mrcComp.MaterialCached = nullptr;
                            mrcComp.CachedMaterialHandle = 0;
                            mrcComp.MaterialCachedLoaded = false;
                            mrcComp.SubmeshMaterialsCached.clear();
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<MeshRendererComponent>>(scene, entID, mrcComp));
                            DetailsPanel::Refresh(editor);
                        }
                    });

                materialsBox->addSlot()
                    .autoHeight()[
                        SNew(SHorizontalBox).spacing(6)
                        + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text(slotLabel).color(editor::EditorColors::TextSecondary)]
                        + hSlot().fill()[matDropTarget]
                    ];
            }

            auto materialsSection = SNew(SExpandableSection);
            materialsSection->title("Materials")
                .expanded(true)
                .headerColor(glm::vec4{0.14f, 0.14f, 0.14f, 1.0f})
                .contentWidget(
                    SNew(SBox).padding(6, 4, 4, 4)[
                        materialsBox
                    ]
                );
            *detailsContent << vSlot().autoHeight()[materialsSection];
                    
                    auto advancedCombo = SNew(SComboBox);
                    advancedCombo->addItem("Create Blocking Volume");
                    advancedCombo->selectIndex(0);
                    advancedCombo->heightOverride(24);

                    auto advancedContent = SNew(SBox).padding(6, 4, 4, 4)[
                        SNew(SHorizontalBox).spacing(6)
                        + hSlot().basis(PropertyLabelWidth)[SNew(SSpacer).widget]
                        + hSlot().fill()[advancedCombo]
                    ];
                        
                    auto advancedSection = SNew(SExpandableSection);
                    advancedSection->title("Advanced")
                        .expanded(false)
                        .headerColor(glm::vec4{0.14f, 0.14f, 0.14f, 1.0f})
                        .contentWidget(advancedContent);
                    *detailsContent << vSlot().autoHeight()[advancedSection];
                }
    }

    void SpriteRendererCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<SpriteRendererComponent>()) {
                    auto& src = entity.GetComponent<SpriteRendererComponent>();
                    auto colorBtn = SNew(Engivix::UI::SButton)[SNew(Engivix::UI::SBox).widthOverride(40).heightOverride(20)[SNew(Engivix::UI::SBorder).backgroundColor(src.Color).padding(0)]]
                        .onClicked([entID, editor]() {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto picker = SNew(Engivix::UI::SColorPicker).color(scene->GetRegistry().get<SpriteRendererComponent>(entID).Color).onColorChanged([entID, editor](const glm::vec4& color) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto srcComp = scene->GetRegistry().get<SpriteRendererComponent>(entID);
                                        srcComp.Color = color;
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SpriteRendererComponent>>(scene, entID, srcComp));
                                        DetailsPanel::Refresh(editor);
                                    }
                                });
                                auto popup = SNew(Engivix::UI::SPopup)[picker];
                                popup->show(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition());
                                Engivix::UI::PopupManager::get().addPopup(popup).anchorPoint(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition()).orientation(Engivix::UI::EPopupOrientation::Below).autoFlip(true);
                            }
                        });
                    std::string textureLabel = src.Texture ? AssetManager::GetPath(src.Texture) : "None (Drag Texture Here)";
                    auto textureDropTarget = SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(4).cornerRadius(2)
                        | [entID, editor](Engivix::UI::SBorder& border) {
                            border.onDrop([entID, editor](const Engivix::UI::FDragDropEvent& e) {
                                if (e.operation && e.operation->getTag() == "Asset") {
                                    std::string path = e.operation->getPayload<std::string>();
                                    if (path.ends_with(".png") || path.ends_with(".jpg")) {
                                        if (auto scene = Application::Get().GetActiveScene()) {
                                            auto srcComp = scene->GetRegistry().get<SpriteRendererComponent>(entID);
                                            srcComp.Texture = AssetManager::ImportAsset(path);
                                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SpriteRendererComponent>>(scene, entID, srcComp));
                                            DetailsPanel::Refresh(editor);
                                            return true;
                                        }
                                    }
                                }
                                return false;
                            });
                        };
                    textureDropTarget->setContent(SNew(STextBlock).text(textureLabel).fontSize(12).color(editor::EditorColors::TextSecondary));
                    auto textureContent = SNew(Engivix::UI::SHorizontalBox).spacing(4) + Engivix::UI::hSlot().fill()[textureDropTarget];
                    if (src.Texture) {
                        *textureContent << SNew(Engivix::UI::SButton).text("X").padding(8, 4).onClicked([entID, editor]() {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto srcComp = scene->GetRegistry().get<SpriteRendererComponent>(entID);
                                srcComp.Texture = 0;
                                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SpriteRendererComponent>>(scene, entID, srcComp));
                                DetailsPanel::Refresh(editor);
                            }
                        }).autoWidth();
                    }
                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Sprite Renderer").bold().fontSize(13) ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Color") ] + hSlot().fill()[colorBtn] ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Texture") ] + hSlot().fill()[textureContent] ]
                        ]
                    ;
                }
    }

    void DirectionalLightCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto scene = Application::Get().GetActiveScene();
        if (entity.HasComponent<DirectionalLightComponent>() && scene) {
            auto& light = entity.GetComponent<DirectionalLightComponent>();
            bool isExpert = DetailsPanel::IsExpertMode("Directional Light");

            auto colorBlock = SNew(SColorBlock)
                .color(glm::vec4(light.Color, 1.0f))
                .size(54.0f, 20.0f)
                .cornerRadius(3.0f)
                .onClicked([entID, editor]() {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        auto picker = SNew(SColorPicker).color(glm::vec4(scene->GetRegistry().get<DirectionalLightComponent>(entID).Color, 1.0f)).onColorChanged([entID, editor](const glm::vec4& color) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<DirectionalLightComponent>(entID);
                                comp.Color = glm::vec3(color);
                                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<DirectionalLightComponent>>(scene, entID, comp));
                                DetailsPanel::Refresh(editor);
                            }
                        });
                        auto popup = SNew(SPopup)[picker];
                        popup->show(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition());
                        Engivix::UI::PopupManager::get().addPopup(popup).anchorPoint(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition()).orientation(EPopupOrientation::Below).autoFlip(true);
                    }
                });

            auto container = SNew(SVerticalBox).spacing(8);

            // Header row with Expert Toggle
            auto headerRow = SNew(SHorizontalBox).vCenter()
                + hSlot().fill().vCenter()[ SNew(STextBlock).text("Directional Light").bold().fontSize(13) ]
                + hSlot().autoWidth().vCenter()[
                    SNew(SButton)
                        .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                        .padding(6, 2)
                        .color(isExpert ? glm::vec4(0.18f, 0.40f, 0.25f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
                        .onClicked([editor, isExpert]() {
                            DetailsPanel::SetExpertMode("Directional Light", !isExpert);
                            DetailsPanel::Refresh(editor);
                        })
                ];
            *container << vSlot().autoHeight()[ headerRow ];

            // Simple Controls
            *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Color") ] + hSlot().autoWidth().vCenter()[colorBlock] ];
            *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Intensity") ] + hSlot().fill()[
                BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::Intensity)
            ]];
            *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Light Shafts") ] + hSlot().fill()[
                BindProperty<DirectionalLightComponent>(SNew(SCheckbox), scene, entID, &DirectionalLightComponent::CastLightShafts)
            ]];

            // Expert Settings (Hidden unless Expert Mode is toggled on)
            if (isExpert) {
                *container << vSlot().autoHeight().padding(0, 4, 0, 2)[
                    SNew(STextBlock).text("CSM & Physical Parameters").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
                ];

                // Cascade Split Lambda (0.0=uniform, 1.0=logarithmic)
                auto lambdaBox = SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[ SNew(SLabel).text("CascadeSplitLambda") ]
                    + hSlot().fill()[
                        SNew(SSlider).min(0.0f).max(1.0f).value(light.CascadeSplitLambda)
                        .onChanged([entID, scene](float v) {
                            if (scene && scene->GetRegistry().valid(entID)) {
                                auto comp = scene->GetRegistry().get<DirectionalLightComponent>(entID);
                                comp.CascadeSplitLambda = v;
                                scene->GetRegistry().replace<DirectionalLightComponent>(entID, comp);
                            }
                        })
                    ];
                *container << vSlot().autoHeight()[ lambdaBox ];

                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Specular Scale") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::SpecularScale)
                ]];
                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Shaft Density") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::LightShaftDensity)
                ]];
                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Shaft Weight") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::LightShaftWeight)
                ]];
                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Shaft Decay") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::LightShaftDecay)
                ]];
                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Shaft Exposure") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::LightShaftExposure)
                ]];
                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Fog Scattering") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::VolumetricFogScattering)
                ]];
            }

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [ container ];
        }
    }

    void PointLightCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<PointLightComponent>()) {
                    auto& light = entity.GetComponent<PointLightComponent>();
                    auto colorBlock = SNew(SColorBlock)
                        .color(glm::vec4(light.Color, 1.0f))
                        .size(54.0f, 20.0f)
                        .cornerRadius(3.0f)
                        .onClicked([entID, editor]() {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto picker = SNew(SColorPicker).color(glm::vec4(scene->GetRegistry().get<PointLightComponent>(entID).Color, 1.0f)).onColorChanged([entID, editor](const glm::vec4& color) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<PointLightComponent>(entID);
                                        comp.Color = glm::vec3(color);
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PointLightComponent>>(scene, entID, comp));
                                        DetailsPanel::Refresh(editor);
                                    }
                                });
                                auto popup = SNew(SPopup)[picker];
                                popup->show(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition());
                                Engivix::UI::PopupManager::get().addPopup(popup).anchorPoint(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition()).orientation(EPopupOrientation::Below).autoFlip(true);
                            }
                        });
                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Point Light").bold().fontSize(13) ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Color") ] + hSlot().autoWidth().vCenter()[colorBlock] ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Intensity") ] + hSlot().fill()[
                                BindProperty<PointLightComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &PointLightComponent::Intensity)
                            ]]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Radius") ] + hSlot().fill()[
                                BindProperty<PointLightComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &PointLightComponent::Radius)
                            ]]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Falloff") ] + hSlot().fill()[
                                BindProperty<PointLightComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &PointLightComponent::Falloff)
                            ]]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(100).vCenter()[ SNew(SLabel).text("Cast Shadows") ] + hSlot().fill()[
                                BindProperty<PointLightComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &PointLightComponent::CastShadows)
                            ]]
                        ]
                    ;
                }
    }

    void CameraCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto s = Application::Get().GetActiveScene();
        if (entity.HasComponent<CameraComponent>() && s) {
                    auto& cc = entity.GetComponent<CameraComponent>();
                    auto projTypeCombo = SNew(SComboBox);
                    projTypeCombo->addItem("Orthographic"); projTypeCombo->addItem("Perspective");
                    projTypeCombo->selectIndex((int)cc.ProjectionType);
                    projTypeCombo->onSelectionChanged([entID, editor](int index, const Engivix::UI::FComboBoxItem&) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<CameraComponent>(entID);
                            comp.ProjectionType = (CameraProjectionType)index;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<CameraComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    });
                    auto cameraFields = SNew(SVerticalBox).spacing(8);
                    
                    constexpr float CameraLabelWidth = 105.0f;

                    *cameraFields
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Projection")]
                            + hSlot().fill()[projTypeCombo]
                        ];

                    if (cc.ProjectionType == CameraProjectionType::Orthographic) {
                        *cameraFields << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Size")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SNumberField), s, entID, &CameraComponent::OrthoSize)]
                        ];
                    } else {
                        *cameraFields << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("FOV")]
                            + hSlot().fill()[BindPropertyDegrees<CameraComponent>(SNew(SNumberField), s, entID, &CameraComponent::PerspFOV)]
                        ];
                    }
                    
                    float CameraComponent::* nearMember = (cc.ProjectionType == CameraProjectionType::Orthographic) ? &CameraComponent::OrthoNear : &CameraComponent::PerspNear;
                    float CameraComponent::* farMember = (cc.ProjectionType == CameraProjectionType::Orthographic) ? &CameraComponent::OrthoFar : &CameraComponent::PerspFar;

                    *cameraFields
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Near")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SNumberField), s, entID, nearMember)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Far")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SNumberField), s, entID, farMember)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Primary")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SCheckbox), s, entID, &CameraComponent::Primary)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Auto Aspect")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SCheckbox), s, entID, &CameraComponent::AutoAspectRatio)]
                        ];

                    auto filmbackCombo = SNew(SComboBox);
                    filmbackCombo->addItem("16:9 Standard");
                    filmbackCombo->addItem("2.39:1 Cinemascope");
                    filmbackCombo->addItem("4:3 Classic Academy");
                    filmbackCombo->addItem("1:1 Square");
                    filmbackCombo->addItem("9:16 Vertical");
                    filmbackCombo->selectIndex((int)cc.FilmbackPreset);
                    filmbackCombo->onSelectionChanged([entID, editor](int index, const Engivix::UI::FComboBoxItem&) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<CameraComponent>(entID);
                            comp.FilmbackPreset = (uint32_t)index;
                            comp.AspectRatio = comp.GetFilmbackAspectRatio();
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<CameraComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    });

                    *cameraFields
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Filmback")]
                            + hSlot().fill()[filmbackCombo]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Safe Frames")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SCheckbox), s, entID, &CameraComponent::ShowSafeFrames)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Focus Plane")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SCheckbox), s, entID, &CameraComponent::DrawDebugFocusPlane)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Focus Dist")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SNumberField), s, entID, &CameraComponent::FocusDistance)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Preview PiP")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SCheckbox), s, entID, &CameraComponent::ShowMiniPreview)]
                        ];

                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Camera").bold().fontSize(13) ]
                            + vSlot().autoHeight()[cameraFields]
                        ]
                    ;
                }
    }

    void Rigidbody2DCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<Rigidbody2DComponent>()) {
                    auto& rb2d = entity.GetComponent<Rigidbody2DComponent>();
                    auto bodyTypeCombo = SNew(SComboBox);
                    bodyTypeCombo->addItem("Static"); bodyTypeCombo->addItem("Kinematic"); bodyTypeCombo->addItem("Dynamic");
                    bodyTypeCombo->selectIndex((int)rb2d.Type);
                    bodyTypeCombo->onSelectionChanged([entID](int index, const Engivix::UI::FComboBoxItem&) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<Rigidbody2DComponent>(entID);
                            comp.Type = (Rigidbody2DComponent::BodyType)index;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<Rigidbody2DComponent>>(scene, entID, comp));
                        }
                    });
                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Rigidbody 2D").bold().fontSize(13) ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Body Type") ] + hSlot().fill()[bodyTypeCombo] ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Fixed Rotation") ] + hSlot().fill()[
                                SNew(SCheckbox).isChecked(rb2d.FixedRotation).onChanged([entID](bool b) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<Rigidbody2DComponent>(entID);
                                        comp.FixedRotation = b;
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<Rigidbody2DComponent>>(scene, entID, comp));
                                    }
                                })
                            ]]
                        ]
                    ;
                }
    }

    void RigidbodyCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<RigidbodyComponent>()) {
                    auto& rb = entity.GetComponent<RigidbodyComponent>();
                    auto bodyTypeCombo = SNew(SComboBox);
                    bodyTypeCombo->addItem("Static"); bodyTypeCombo->addItem("Kinematic"); bodyTypeCombo->addItem("Dynamic");
                    bodyTypeCombo->selectIndex((int)rb.Type);
                    bodyTypeCombo->onSelectionChanged([entID](int index, const Engivix::UI::FComboBoxItem&) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<RigidbodyComponent>(entID);
                            comp.Type = (RigidbodyComponent::BodyType)index;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RigidbodyComponent>>(scene, entID, comp));
                        }
                    });
                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Rigidbody").bold().fontSize(13) ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Body Type") ] + hSlot().fill()[bodyTypeCombo] ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Mass") ] + hSlot().fill()[
                                BindProperty<RigidbodyComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &RigidbodyComponent::Mass)
                            ]]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Continuous CD") ] + hSlot().fill()[
                                BindProperty<RigidbodyComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &RigidbodyComponent::UseCCD, [entID]() {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        if (auto pw = scene->GetPhysicsWorld()) {
                                            const auto& rbComp = scene->GetRegistry().get<RigidbodyComponent>(entID);
                                            pw->SetUseCCD((uint32_t)entID, rbComp.UseCCD);
                                        }
                                    }
                                })
                            ]]
                        ]
                    ;
                }
    }

    void NativeScriptCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<NativeScriptComponent>()) {
                    auto& nsc = entity.GetComponent<NativeScriptComponent>();
                    auto scriptCombo = SNew(SComboBox);
                    scriptCombo->addItem("(None)");
                    auto available = ScriptEngine::GetAvailableScripts();
                    int selectedIdx = 0; // 0 = "(None)"
                    for (int i = 0; i < (int)available.size(); i++) {
                        scriptCombo->addItem(available[i]);
                        if (available[i] == nsc.ScriptName) selectedIdx = i + 1;
                    }
                    if (selectedIdx >= 0) scriptCombo->selectIndex(selectedIdx);
                    scriptCombo->onSelectionChanged([entID, editor](int index, const Engivix::UI::FComboBoxItem& item) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                            comp.ScriptName = (index == 0) ? "" : item.label;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    });

                    // "New Script" button — opens dialog to create Lua or C++ script
                    auto newScriptBtn = SNew(SButton).text("+ New Script").onClicked([editor, entID, scriptCombo]() {
                        auto namePtr = std::make_shared<std::string>("NewScript");
                        auto typePtr = std::make_shared<std::string>("Lua");
                        Ref<Engivix::UI::SFormDialog> dialog;
                        SAssignNew(dialog, Engivix::UI::SFormDialog);
                        dialog->construct();
                        dialog->title("Create Script");
                        dialog->size({350, 200});
                        auto nameInput = SNew(SEditableText).text("NewScript")
                            .onTextChanged([namePtr](const std::string& v) { *namePtr = v; });
                        dialog->addInputSection("Script Name:", nameInput);
                        auto typeCombo = SNew(SComboBox);
                        typeCombo->addItem("Lua"); typeCombo->addItem("C++");
                        typeCombo->selectIndex(0);
                        typeCombo->onSelectionChanged([typePtr](int, const FComboBoxItem& item) { *typePtr = item.label; });
                        dialog->addInputSection("Language:", typeCombo);
                        dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
                        dialog->addAction("Create", [dialog, namePtr, typePtr, editor, entID]() mutable {
                            std::string name = namePtr->empty() ? "NewScript" : *namePtr;
                            std::string ext = (*typePtr == "Lua") ? ".lua" : ".cpp";
                            auto& app = static_cast<EditorApp&>(Application::Get());
                            auto projectDir = std::filesystem::path(app.GetProjectManager().GetActiveProjectPath()).parent_path();
                            auto scriptDir = projectDir / "src";
                            std::filesystem::create_directories(scriptDir);
                            auto filepath = scriptDir / (name + ext);
                            std::ofstream file(filepath);
                            if (*typePtr == "Lua") {
                                file << "-- " << name << ".lua\nfunction OnCreate()\n    \nend\n\nfunction OnUpdate(dt)\n    \nend\n";
                            } else {
                                file << "#include \"Engivix/Core.h\"\n#include \"Engivix/Scene/ScriptableEntity.h\"\n\nclass " << name << " : public Engivix::ScriptableEntity {\npublic:\n    void OnCreate() override {}\n    void OnUpdate(float dt) override {}\n};\n";
                            }
                            file.close();
                            DetailsPanel::Refresh(editor);
                            dialog->close(true);
                        });
                        dialog->show();
                    });

                    auto varContainer = SNew(SVerticalBox).spacing(6);
                    auto vars = ScriptEngine::GetScriptVariables(nsc.ScriptName);
                    for (auto& var : vars) {
                        Ref<Engivix::UI::SWidget> varWidget;
                        std::string varName = var.Name;

                        // Parse attributes
                        bool hasRange = false;
                        float minVal = 0.0f;
                        float maxVal = 100.0f;
                        std::string tooltipText;
                        std::string headerText;

                        for (auto& attr : var.Attributes) {
                            if (attr.Type == Engivix::Attribute::AttrType::Range) {
                                hasRange = true;
                                minVal = attr.Min;
                                maxVal = attr.Max;
                            } else if (attr.Type == Engivix::Attribute::AttrType::Tooltip) {
                                tooltipText = attr.Text;
                            } else if (attr.Type == Engivix::Attribute::AttrType::Header) {
                                headerText = attr.Text;
                            }
                        }

                        // Add Header if defined
                        if (!headerText.empty()) {
                            *varContainer << SNew(SHorizontalBox) 
                                + hSlot().autoWidth().vCenter().padding(0, 8, 0, 4)[
                                    SNew(SLabel).text("== " + headerText + " ==")
                                ];
                        }

                        if (var.Type == Engivix::ReflectableType::Float) {
                            float currentVal = 0.0f;
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(float*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(float)) currentVal = std::any_cast<float>(stored);
                            }
                            if (hasRange) {
                                varWidget = SNew(SSlider).min(minVal).max(maxVal).value(currentVal).onChanged([entID, varName](float v) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                        comp.StoredVariables[varName] = v;
                                        if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(float*)liveVar.Data = v; break; } } }
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                    }
                                });
                            } else {
                                varWidget = SNew(SNumberField).value(currentVal).onValueChanged([entID, varName](float v) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                        comp.StoredVariables[varName] = v;
                                        if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(float*)liveVar.Data = v; break; } } }
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                    }
                                });
                            }
                        }
                        else if (var.Type == Engivix::ReflectableType::Int) {
                            int currentVal = 0;
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(int*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(int)) currentVal = std::any_cast<int>(stored);
                            }
                            if (hasRange) {
                                varWidget = SNew(SSlider).min(minVal).max(maxVal).value((float)currentVal).onChanged([entID, varName](float v) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                        int iv = (int)v; comp.StoredVariables[varName] = iv;
                                        if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(int*)liveVar.Data = iv; break; } } }
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                    }
                                });
                            } else {
                                varWidget = SNew(SNumberField).value((float)currentVal).onValueChanged([entID, varName](float v) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                        int iv = (int)v; comp.StoredVariables[varName] = iv;
                                        if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(int*)liveVar.Data = iv; break; } } }
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                    }
                                });
                            }
                        }
                        else if (var.Type == Engivix::ReflectableType::Bool) {
                            bool currentVal = false;
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(bool*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(bool)) currentVal = std::any_cast<bool>(stored);
                            }
                            varWidget = SNew(SCheckbox).isChecked(currentVal).onChanged([entID, varName](bool v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                    comp.StoredVariables[varName] = v;
                                    if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(bool*)liveVar.Data = v; break; } } }
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (var.Type == Engivix::ReflectableType::String) {
                            std::string currentVal = "";
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(std::string*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(std::string)) currentVal = std::any_cast<std::string>(stored);
                            }
                            varWidget = SNew(SEditableText).text(currentVal).onTextCommitted([entID, varName](const std::string& v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                    comp.StoredVariables[varName] = v;
                                    if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(std::string*)liveVar.Data = v; break; } } }
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (var.Type == Engivix::ReflectableType::Vec3) {
                            glm::vec3 currentVal{0.0f};
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(glm::vec3*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(glm::vec3)) currentVal = std::any_cast<glm::vec3>(stored);
                            }
                            varWidget = SNew(SVectorInput).value(currentVal).onValueChanged([entID, varName](const glm::vec3& v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                    comp.StoredVariables[varName] = v;
                                    if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(glm::vec3*)liveVar.Data = v; break; } } }
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (var.Type == Engivix::ReflectableType::Vec4) {
                            glm::vec4 currentVal{1.0f};
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(glm::vec4*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(glm::vec4)) currentVal = std::any_cast<glm::vec4>(stored);
                            }
                            varWidget = SNew(SColorPicker).color(currentVal).onColorChanged([entID, varName](const glm::vec4& v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                    comp.StoredVariables[varName] = v;
                                    if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(glm::vec4*)liveVar.Data = v; break; } } }
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                }
                            });
                        }

                        // Apply tooltip if defined
                        if (varWidget && !tooltipText.empty()) {
                            varWidget->tooltip(tooltipText);
                        }

                        if (varWidget) *varContainer << SNew(SHorizontalBox) + hSlot().basis(100).vCenter()[SNew(SLabel).text(varName)] + hSlot().fill()[varWidget].autoHeight();
                    }
                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Script").bold().fontSize(13) ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().fill()[scriptCombo] + hSlot().autoWidth()[newScriptBtn] ]
                            + vSlot().autoHeight()[ SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(1)[SNew(SSpacer).height(1)] ]
                            + vSlot().autoHeight()[ varContainer ]
                        ]
                    ;
                }
    }

    void SkySphereCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto s = Application::Get().GetActiveScene();
        if (entity.HasComponent<SkySphereComponent>() && s) {
            auto& sky = entity.GetComponent<SkySphereComponent>();
            bool isExpert = DetailsPanel::IsExpertMode("Sky Sphere");

            auto container = SNew(SVerticalBox).spacing(8);

            // 1. Header row with Expert Toggle
            auto headerRow = SNew(SHorizontalBox).vCenter()
                + hSlot().fill().vCenter()[ SNew(STextBlock).text("Sky Atmosphere").bold().fontSize(13) ]
                + hSlot().autoWidth().vCenter()[
                    SNew(SButton)
                        .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                        .padding(6, 2)
                        .color(isExpert ? glm::vec4(0.18f, 0.40f, 0.25f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
                        .onClicked([editor, isExpert]() {
                            DetailsPanel::SetExpertMode("Sky Sphere", !isExpert);
                            DetailsPanel::Refresh(editor);
                        })
                ];
            *container << vSlot().autoHeight()[ headerRow ];

            // 2. Ready Environment Presets Dropdown
            auto presetCombo = SNew(SComboBox);
            presetCombo->addItem("Select Preset...");
            presetCombo->addItem("Sunny AAA Day");
            presetCombo->addItem("Cyberpunk Night");
            presetCombo->addItem("Golden Hour Sunset");
            presetCombo->addItem("Horror Fog");
            presetCombo->selectIndex(0);
            presetCombo->onSelectionChanged([editor, s](int idx, const FComboBoxItem& item) {
                if (idx > 0) {
                    EnvironmentAtmosphereManager::ApplyNamedPreset(s, item.label);
                    DetailsPanel::Refresh(editor);
                    editor->ShowNotification("Applied Environment Preset: " + item.label, 1);
                }
            });

            auto presetRow = SNew(SHorizontalBox).vCenter()
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Environment Preset") ]
                + hSlot().fill().vCenter()[ presetCombo ];
            *container << vSlot().autoHeight()[ presetRow ];

            // 3. 4 Simple Environment Sliders
            *container << vSlot().autoHeight().padding(0, 4, 0, 2)[
                SNew(STextBlock).text("Quick Environment Controls").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
            ];

            // Slider 1: Sun Pitch / Time of Day (-90 to +90 degrees)
            float initialPitch = -45.0f;
            float initialYaw = 35.0f;
            entt::entity primarySun = EnvironmentAtmosphereManager::FindPrimarySun(s);
            if (primarySun != entt::null && s->GetRegistry().valid(primarySun) && s->GetRegistry().all_of<TransformComponent>(primarySun)) {
                glm::vec3 rot = s->GetRegistry().get<TransformComponent>(primarySun).Rotation;
                initialPitch = glm::degrees(rot.x);
                initialYaw = glm::degrees(rot.y);
            }

            auto sunPitchSlider = SNew(SSlider).min(-90.0f).max(90.0f).value(initialPitch)
                .onChanged([s, initialYaw](float pitch) {
                    EnvironmentAtmosphereManager::SetSunAngles(s, pitch, initialYaw);
                });
            auto sunPitchRow = SNew(SHorizontalBox).vCenter()
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Time of Day (Sun Pitch)") ]
                + hSlot().fill().vCenter()[ sunPitchSlider ];
            *container << vSlot().autoHeight()[ sunPitchRow ];

            // Slider 2: Sun Brightness / Intensity (0.0 to 50.0)
            auto sunIntensitySlider = SNew(SSlider).min(0.0f).max(50.0f).value(sky.SunIntensity)
                .onChanged([s, entID](float val) {
                    if (s && s->GetRegistry().valid(entID)) {
                        auto& sc = s->GetRegistry().get<SkySphereComponent>(entID);
                        sc.SunIntensity = val;
                        Renderer3D::SetEnvironment(sc);

                        // Also scale primary directional light
                        entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(s);
                        if (sun != entt::null && s->GetRegistry().valid(sun) && s->GetRegistry().all_of<DirectionalLightComponent>(sun)) {
                            s->GetRegistry().get<DirectionalLightComponent>(sun).Intensity = std::max(0.05f, val / 16.0f);
                        }
                    }
                });
            auto sunIntensityRow = SNew(SHorizontalBox).vCenter()
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Sun Brightness") ]
                + hSlot().fill().vCenter()[ sunIntensitySlider ];
            *container << vSlot().autoHeight()[ sunIntensityRow ];

            // Slider 3: Atmosphere / Fog Density (0.0 to 2.0 mapped to Mie)
            float curHaze = std::clamp((sky.MieScattering * 1e6f - 10.0f) / 100.0f, 0.0f, 2.0f);
            auto fogDensitySlider = SNew(SSlider).min(0.0f).max(2.0f).value(curHaze)
                .onChanged([s, entID](float val) {
                    if (s && s->GetRegistry().valid(entID)) {
                        auto& sc = s->GetRegistry().get<SkySphereComponent>(entID);
                        sc.MieScattering = (val * 100.0f + 10.0f) * 1e-6f;
                        Renderer3D::SetEnvironment(sc);
                    }
                });
            auto fogDensityRow = SNew(SHorizontalBox).vCenter()
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Fog / Haze Density") ]
                + hSlot().fill().vCenter()[ fogDensitySlider ];
            *container << vSlot().autoHeight()[ fogDensityRow ];

            // Slider 4: Cloud Density / Coverage (0.0 to 1.0)
            auto cloudsDensitySlider = SNew(SSlider).min(0.0f).max(1.0f).value(sky.CloudsDensity)
                .onChanged([s, entID](float val) {
                    if (s && s->GetRegistry().valid(entID)) {
                        auto& sc = s->GetRegistry().get<SkySphereComponent>(entID);
                        sc.CloudsDensity = val;
                        Renderer3D::SetEnvironment(sc);
                    }
                });
            auto cloudsDensityRow = SNew(SHorizontalBox).vCenter()
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Cloud Coverage") ]
                + hSlot().fill().vCenter()[ cloudsDensitySlider ];
            *container << vSlot().autoHeight()[ cloudsDensityRow ];

            // 4. Profile Sharing Buttons (Save / Load PostProcessProfile.json)
            auto profileBox = SNew(SHorizontalBox).spacing(8).vCenter()
                + hSlot().fill().vCenter()[
                    SNew(SButton).text("Save Preset / Profile").padding(6, 4).color(glm::vec4(0.18f, 0.38f, 0.60f, 1.0f))
                        .onClicked([editor, s]() {
                            if (EnvironmentAtmosphereManager::SavePostProcessProfile(s, "Saved/PostProcessProfile.json")) {
                                editor->ShowNotification("Saved Profile to Saved/PostProcessProfile.json", 1);
                            } else {
                                editor->ShowNotification("Failed to save profile", 2);
                            }
                        })
                ]
                + hSlot().fill().vCenter()[
                    SNew(SButton).text("Load Profile").padding(6, 4).color(glm::vec4(0.24f, 0.50f, 0.35f, 1.0f))
                        .onClicked([editor, s]() {
                            if (EnvironmentAtmosphereManager::LoadPostProcessProfile(s, "Saved/PostProcessProfile.json")) {
                                DetailsPanel::Refresh(editor);
                                editor->ShowNotification("Loaded Profile from Saved/PostProcessProfile.json", 1);
                            } else {
                                editor->ShowNotification("No profile found at Saved/PostProcessProfile.json", 2);
                            }
                        })
                ];
            *container << vSlot().autoHeight().padding(0, 4)[ profileBox ];

            // 5. Expert Settings (reveals all precise physical atmospheric parameters)
            if (isExpert) {
                *container << vSlot().autoHeight().padding(0, 6, 0, 2)[
                    SNew(STextBlock).text("Precise Physical Atmosphere").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
                ];

                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Rayleigh Scatter")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SVectorInput), s, entID, &SkySphereComponent::RayleighScattering)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Rayleigh Height")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::RayleighScaleHeight)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Mie Scattering")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::MieScattering)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Mie Height")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::MieScaleHeight)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Mie Directional G")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::MieDirectionalG)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Planet Radius")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::PlanetRadius)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Atmosphere Radius")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::AtmosphereRadius)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Sky Tint")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SVectorInput), s, entID, &SkySphereComponent::SkyTint)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Horizon Tint")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SVectorInput), s, entID, &SkySphereComponent::HorizonTint)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Clouds Height")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::CloudsHeight)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Clouds Speed")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::CloudsSpeed)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Clouds Color")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SVectorInput), s, entID, &SkySphereComponent::CloudsColor)]
                ];
            }

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [ container ];
        }
    }

    void PostProcessVolumeCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto s = Application::Get().GetActiveScene();
        if (entity.HasComponent<PostProcessVolumeComponent>() && s) {
            auto& pp = entity.GetComponent<PostProcessVolumeComponent>();
            bool isExpert = DetailsPanel::IsExpertMode("Post Process Volume");
            auto container = SNew(SVerticalBox).spacing(8);

            // 1. Header row with Expert Toggle
            auto headerRow = SNew(SHorizontalBox).vCenter()
                + hSlot().fill().vCenter()[ SNew(STextBlock).text("PostProcess Volume").bold().fontSize(13) ]
                + hSlot().autoWidth().vCenter()[
                    SNew(SButton)
                        .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                        .padding(6, 2)
                        .color(isExpert ? glm::vec4(0.18f, 0.40f, 0.25f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
                        .onClicked([editor, isExpert]() {
                            DetailsPanel::SetExpertMode("Post Process Volume", !isExpert);
                            DetailsPanel::Refresh(editor);
                        })
                ];
            *container << vSlot().autoHeight()[ headerRow ];

            // Volume Settings
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Enabled")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SCheckbox), s, entID, &PostProcessVolumeComponent::Enabled)]
            ];
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Infinite Extent (Unbound)")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SCheckbox), s, entID, &PostProcessVolumeComponent::Unbound)]
            ];

            // 2. Profile Sharing Buttons (Save / Load PostProcessProfile.json)
            auto profileBox = SNew(SHorizontalBox).spacing(8).vCenter()
                + hSlot().fill().vCenter()[
                    SNew(SButton).text("Save Preset / Profile").padding(6, 4).color(glm::vec4(0.18f, 0.38f, 0.60f, 1.0f))
                        .onClicked([editor, s]() {
                            if (EnvironmentAtmosphereManager::SavePostProcessProfile(s, "Saved/PostProcessProfile.json")) {
                                editor->ShowNotification("Saved Profile to Saved/PostProcessProfile.json", 1);
                            } else {
                                editor->ShowNotification("Failed to save profile", 2);
                            }
                        })
                ]
                + hSlot().fill().vCenter()[
                    SNew(SButton).text("Load Profile").padding(6, 4).color(glm::vec4(0.24f, 0.50f, 0.35f, 1.0f))
                        .onClicked([editor, s]() {
                            if (EnvironmentAtmosphereManager::LoadPostProcessProfile(s, "Saved/PostProcessProfile.json")) {
                                DetailsPanel::Refresh(editor);
                                editor->ShowNotification("Loaded Profile from Saved/PostProcessProfile.json", 1);
                            } else {
                                editor->ShowNotification("No profile found at Saved/PostProcessProfile.json", 2);
                            }
                        })
                ];
            *container << vSlot().autoHeight().padding(0, 4)[ profileBox ];

            // 3. Simple Controls (Bloom, SSAO, SSR, Exposure)
            *container << vSlot().autoHeight().padding(0, 6, 0, 2)[
                SNew(STextBlock).text("Effects (Quick Controls)").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
            ];

            // Bloom
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Bloom Enabled")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SCheckbox), s, entID, &PostProcessVolumeComponent::BloomEnabled)]
            ];
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Bloom Intensity")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::BloomIntensity)]
            ];

            // SSAO
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSAO Enabled")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SCheckbox), s, entID, &PostProcessVolumeComponent::SSAOEnabled)]
            ];
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSAO Intensity")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::SSAOIntensity)]
            ];

            // SSR
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSR Enabled")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SCheckbox), s, entID, &PostProcessVolumeComponent::SSREnabled)]
            ];
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSR Intensity")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::SSRIntensity)]
            ];

            // Exposure
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Auto Exposure")]
                + hSlot().fill()[
                    SNew(SCheckbox).isChecked(pp.AutoExposure.Enabled).onChanged([entID](bool checked) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                            comp.AutoExposure.Enabled = checked;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PostProcessVolumeComponent>>(scene, entID, comp));
                        }
                    })
                ]
            ];
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Exposure Compensation")]
                + hSlot().fill()[
                    SNew(SNumberField).value(pp.AutoExposure.ExposureCompensation).onValueChanged([entID](float val) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                            comp.AutoExposure.ExposureCompensation = val;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PostProcessVolumeComponent>>(scene, entID, comp));
                        }
                    })
                ]
            ];

            // 4. Expert Settings (reveals all precise physical & mathematical parameters)
            if (isExpert) {
                *container << vSlot().autoHeight().padding(0, 8, 0, 2)[
                    SNew(STextBlock).text("Expert PostProcess Parameters").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
                ];

                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Priority")]
                    + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::Priority)]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Blend Weight")]
                    + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::BlendWeight)]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Bloom Threshold")]
                    + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::BloomThreshold)]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSAO Radius")]
                    + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::SSAORadius)]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSR Max Roughness")]
                    + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::SSRMaxRoughness)]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSR Steps")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(static_cast<float>(pp.SSRSteps))
                        .min(1.0f).max(128.0f)
                        .onValueChanged([entID, s](float val) {
                            if (s && s->GetRegistry().valid(entID)) {
                                auto comp = s->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.SSRSteps = static_cast<int>(std::round(val));
                                s->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];

                // Auto Exposure Expert Bounds (HistogramLogMin, HistogramLogMax, MinEV100, MaxEV100, Speeds)
                *container << vSlot().autoHeight().padding(0, 6, 0, 2)[
                    SNew(STextBlock).text("Auto-Exposure Histogram & Bounds").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("HistogramLogMin")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.HistogramLogMin).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.HistogramLogMin = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("HistogramLogMax")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.HistogramLogMax).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.HistogramLogMax = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Min EV100")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.MinEV100).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.MinEV100 = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Max EV100")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.MaxEV100).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.MaxEV100 = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Adaptation Speed Up")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.SpeedUp).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.SpeedUp = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Adaptation Speed Down")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.SpeedDown).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.SpeedDown = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
            }

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [container];
        }
    }

    void UICustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (!entity.HasComponent<UIComponent>()) return;

        auto& ui = entity.GetComponent<UIComponent>();
        auto container = SNew(SVerticalBox).spacing(8);

        // 1. Header: Component Title + "Open in UI Designer"
        auto headerRow = SNew(SHorizontalBox).spacing(8).vCenter()
            + hSlot().fill().vCenter()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().autoWidth().vCenter()[
                    Engivix::UI::Icon("layout").iconSize(14).color(glm::vec4(0.3f, 0.7f, 1.0f, 1.0f))
                ]
                + hSlot().autoWidth().vCenter()[
                    SNew(STextBlock).text("UI Component").bold().fontSize(13)
                ]
            ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton).padding(8, 4).cornerRadius(4.0f)
                    .color(glm::vec4(0.12f, 0.42f, 0.78f, 0.95f))
                    [
                        SNew(SHorizontalBox).spacing(4).vCenter()
                        + hSlot().autoWidth().vCenter()[ Engivix::UI::Icon("edit-3").iconSize(11) ]
                        + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("Open Designer").fontSize(10).bold() ]
                    ]
                    .onClicked([editor]() {
                        UIEditorPanel::ShowInTab(editor);
                    })
            ];
        *container << vSlot().autoHeight()[headerRow];

        // Asset / Entity storage status
        std::string assetStatus = ui.AssetPath.empty() ? "Embedded UI (Stored in Entity)" : ("Asset: " + ui.AssetPath);
        *container << vSlot().autoHeight()[
            SNew(STextBlock).text(assetStatus).fontSize(10).color(editor::EditorColors::TextSecondary)
        ];

        *container << vSlot().autoHeight()[
            SNew(SBorder).heightOverride(1.0f).backgroundColor(glm::vec4(0.2f, 0.2f, 0.22f, 0.8f))
        ];

        // 2. UI Space (ScreenSpace HUD vs WorldSpace 3D)
        auto spaceCombo = SNew(SComboBox);
        spaceCombo->addItem("Screen Space (Game HUD Overlay)");
        spaceCombo->addItem("World Space (3D In-World Billboard)");
        spaceCombo->selectIndex(ui.Space == EUISpace::ScreenSpace ? 0 : 1);
        spaceCombo->onSelectionChanged([entID, editor](int idx, const FComboBoxItem&) {
            if (auto s = Application::Get().GetActiveScene()) {
                auto comp = s->GetRegistry().get<UIComponent>(entID);
                comp.Space = (idx == 0) ? EUISpace::ScreenSpace : EUISpace::WorldSpace;
                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<UIComponent>>(s, entID, comp));
                DetailsPanel::Refresh(editor);
            }
        });

        *container << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6).vCenter()
            + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Render Space").fontSize(11).color(editor::EditorColors::TextSecondary) ]
            + hSlot().fill().vCenter()[ spaceCombo ]
        ];

        if (ui.Space == EUISpace::ScreenSpace) {
            // --- ScreenSpace: Canvas Scaler Options ---
            auto scaleModeCombo = SNew(SComboBox);
            scaleModeCombo->addItem("Scale With Screen Size");
            scaleModeCombo->addItem("Constant Pixel Size");
            scaleModeCombo->selectIndex(ui.ScaleMode == EUICanvasScaleMode::ScaleWithScreenSize ? 0 : 1);
            scaleModeCombo->onSelectionChanged([entID, editor](int idx, const FComboBoxItem&) {
                if (auto s = Application::Get().GetActiveScene()) {
                    auto comp = s->GetRegistry().get<UIComponent>(entID);
                    comp.ScaleMode = (idx == 0) ? EUICanvasScaleMode::ScaleWithScreenSize : EUICanvasScaleMode::ConstantPixelSize;
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<UIComponent>>(s, entID, comp));
                    DetailsPanel::Refresh(editor);
                }
            });

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Scale Mode").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                + hSlot().fill().vCenter()[ scaleModeCombo ]
            ];

            if (ui.ScaleMode == EUICanvasScaleMode::ScaleWithScreenSize) {
                // Reference Resolution (X, Y)
                auto refResX = SNew(SSpinBox<float>).value((double)ui.ReferenceResolution.x).min(320.0).max(7680.0).step(10.0)
                    .onValueChanged([entID](double val) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            s->GetRegistry().get<UIComponent>(entID).ReferenceResolution.x = (float)val;
                        }
                    });
                auto refResY = SNew(SSpinBox<float>).value((double)ui.ReferenceResolution.y).min(240.0).max(4320.0).step(10.0)
                    .onValueChanged([entID](double val) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            s->GetRegistry().get<UIComponent>(entID).ReferenceResolution.y = (float)val;
                        }
                    });

                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Reference Res").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                    + hSlot().fill().vCenter()[
                        SNew(SHorizontalBox).spacing(4).vCenter()
                        + hSlot().fill().vCenter()[ refResX ]
                        + hSlot().fill().vCenter()[ refResY ]
                    ]
                ];

                // Screen Match Mode
                auto matchModeCombo = SNew(SComboBox);
                matchModeCombo->addItem("Match Width Or Height");
                matchModeCombo->addItem("Expand");
                matchModeCombo->addItem("Shrink");
                matchModeCombo->selectIndex((int)ui.ScreenMatchMode);
                matchModeCombo->onSelectionChanged([entID, editor](int idx, const FComboBoxItem&) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        auto comp = s->GetRegistry().get<UIComponent>(entID);
                        comp.ScreenMatchMode = (EUIScreenMatchMode)idx;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<UIComponent>>(s, entID, comp));
                        DetailsPanel::Refresh(editor);
                    }
                });

                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Match Mode").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                    + hSlot().fill().vCenter()[ matchModeCombo ]
                ];

                if (ui.ScreenMatchMode == EUIScreenMatchMode::MatchWidthOrHeight) {
                    auto matchSlider = SNew(SSlider).value(ui.MatchWidthOrHeight).min(0.0f).max(1.0f)
                        .onValueChanged([entID](float val) {
                            if (auto s = Application::Get().GetActiveScene()) {
                                s->GetRegistry().get<UIComponent>(entID).MatchWidthOrHeight = val;
                            }
                        });

                    *container << vSlot().autoHeight()[
                        SNew(SHorizontalBox).spacing(6).vCenter()
                        + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Match (W .. H)").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                        + hSlot().fill().vCenter()[ matchSlider ]
                    ];
                }
            }
        } else {
            // --- WorldSpace: 3D Billboard & Size Options ---
            auto worldSizeX = SNew(SSpinBox<float>).value((double)ui.WorldSize.x).min(0.05).max(100.0).step(0.1)
                .onValueChanged([entID](double val) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        s->GetRegistry().get<UIComponent>(entID).WorldSize.x = (float)val;
                    }
                });
            auto worldSizeY = SNew(SSpinBox<float>).value((double)ui.WorldSize.y).min(0.05).max(100.0).step(0.1)
                .onValueChanged([entID](double val) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        s->GetRegistry().get<UIComponent>(entID).WorldSize.y = (float)val;
                    }
                });

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("World Size (m)").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                + hSlot().fill().vCenter()[
                    SNew(SHorizontalBox).spacing(4).vCenter()
                    + hSlot().fill().vCenter()[ worldSizeX ]
                    + hSlot().fill().vCenter()[ worldSizeY ]
                ]
            ];

            // World Offset (X, Y, Z)
            auto offX = SNew(SSpinBox<float>).value((double)ui.WorldOffset.x).step(0.1).onValueChanged([entID](double v){ if (auto s = Application::Get().GetActiveScene()) s->GetRegistry().get<UIComponent>(entID).WorldOffset.x = (float)v; });
            auto offY = SNew(SSpinBox<float>).value((double)ui.WorldOffset.y).step(0.1).onValueChanged([entID](double v){ if (auto s = Application::Get().GetActiveScene()) s->GetRegistry().get<UIComponent>(entID).WorldOffset.y = (float)v; });
            auto offZ = SNew(SSpinBox<float>).value((double)ui.WorldOffset.z).step(0.1).onValueChanged([entID](double v){ if (auto s = Application::Get().GetActiveScene()) s->GetRegistry().get<UIComponent>(entID).WorldOffset.z = (float)v; });

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Offset (XYZ)").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                + hSlot().fill().vCenter()[
                    SNew(SHorizontalBox).spacing(4).vCenter()
                    + hSlot().fill().vCenter()[ offX ]
                    + hSlot().fill().vCenter()[ offY ]
                    + hSlot().fill().vCenter()[ offZ ]
                ]
            ];

            // Render Target Resolution (FBO size)
            auto rtX = SNew(SSpinBox<float>).value((double)ui.RenderTargetResolution.x).min(64.0).max(2048.0).step(64.0)
                .onValueChanged([entID](double v){ if (auto s = Application::Get().GetActiveScene()) s->GetRegistry().get<UIComponent>(entID).RenderTargetResolution.x = (float)v; });
            auto rtY = SNew(SSpinBox<float>).value((double)ui.RenderTargetResolution.y).min(64.0).max(2048.0).step(64.0)
                .onValueChanged([entID](double v){ if (auto s = Application::Get().GetActiveScene()) s->GetRegistry().get<UIComponent>(entID).RenderTargetResolution.y = (float)v; });

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("FBO Resolution").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                + hSlot().fill().vCenter()[
                    SNew(SHorizontalBox).spacing(4).vCenter()
                    + hSlot().fill().vCenter()[ rtX ]
                    + hSlot().fill().vCenter()[ rtY ]
                ]
            ];

            // Billboard toggle button
            auto billboardBtn = SNew(SButton).padding(10, 4).cornerRadius(4.0f)
                .color(ui.Billboard ? glm::vec4(0.15f, 0.55f, 0.22f, 0.95f) : glm::vec4(0.2f, 0.2f, 0.24f, 0.85f))
                .text(ui.Billboard ? "Billboard: ON (Camera Facing)" : "Billboard: OFF (Oriented in 3D)")
                .onClicked([entID, editor]() {
                    if (auto s = Application::Get().GetActiveScene()) {
                        auto comp = s->GetRegistry().get<UIComponent>(entID);
                        comp.Billboard = !comp.Billboard;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<UIComponent>>(s, entID, comp));
                        DetailsPanel::Refresh(editor);
                    }
                });

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Camera Align").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                + hSlot().fill().vCenter()[ billboardBtn ]
            ];
        }

        *detailsContent << 
            SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
            [container];
    }

    void BlueprintCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<BlueprintComponent>()) {
            auto& bc = entity.GetComponent<BlueprintComponent>();
            auto bpCombo = SNew(SComboBox);
            bpCombo->addItem("(None)");
            int selectedIdx = 0;
            // Retrieve all indexed Blueprints project-wide via AssetRegistry
            std::vector<AssetMetadata> bpAssets = AssetRegistry::GetAssetsOfType(AssetType::Blueprint);
            for (size_t i = 0; i < bpAssets.size(); ++i) {
                const auto& meta = bpAssets[i];
                std::string stem = std::filesystem::path(meta.FilePath).stem().string();
                bpCombo->addItem(stem.empty() ? meta.FilePath : stem);
                if (bc.BlueprintAsset != 0) {
                    if (meta.Handle == bc.BlueprintAsset) {
                        selectedIdx = static_cast<int>(i + 1);
                    }
                } else if (!bc.BlueprintName.empty() && stem == bc.BlueprintName) {
                    selectedIdx = static_cast<int>(i + 1);
                }
            }
            bpCombo->selectIndex(selectedIdx);
            bpCombo->onSelectionChanged([entID, bpAssets, editor](int index, const FComboBoxItem&) {
                if (auto scene = Application::Get().GetActiveScene()) {
                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                    if (index > 0 && index <= (int)bpAssets.size()) {
                        const auto& meta = bpAssets[index - 1];
                        comp.BlueprintName = std::filesystem::path(meta.FilePath).stem().string();
                        comp.BlueprintAsset = meta.Handle ? meta.Handle : AssetManager::ImportAsset(meta.FilePath);
                        AssetManager::ImportAsset(meta.FilePath);
                    } else {
                        comp.BlueprintName.clear();
                        comp.BlueprintAsset = 0;
                    }
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                    DetailsPanel::Refresh(editor);
                }
            });
            auto bpSection = SNew(SVerticalBox).spacing(8);
            *bpSection << SNew(SHorizontalBox) + hSlot().fill()[bpCombo].autoHeight();

            if (bc.BlueprintAsset) {
                auto bpAsset = AssetManager::GetAsset<AssetType::Blueprint>(bc.BlueprintAsset);
                if (bpAsset) {
                    auto varContainer = SNew(SVerticalBox).spacing(6);
                    int editableVarCount = 0;
                    for (auto& var : bpAsset->Variables) {
                        if (!var.IsInstanceEditable) continue;

                        Ref<Engivix::UI::SWidget> varWidget;
                        std::string varName = var.Name;
                        
                        // Check if overridden
                        bool isOverridden = bc.PropertyOverrides.find(varName) != bc.PropertyOverrides.end();
                        BPVariant currentVal;
                        if (isOverridden) {
                            currentVal = bc.PropertyOverrides.at(varName);
                        } else {
                            // Parse DefaultValue string to BPVariant based on var.Type
                            switch (var.Type) {
                                case BlueprintVariableType::Float: {
                                    float val = 0.0f;
                                    if (!var.DefaultValue.empty()) {
                                        try { val = std::stof(var.DefaultValue); } catch (...) {}
                                    }
                                    currentVal = val;
                                    break;
                                }
                                case BlueprintVariableType::Int: {
                                    int val = 0;
                                    if (!var.DefaultValue.empty()) {
                                        try { val = std::stoi(var.DefaultValue); } catch (...) {}
                                    }
                                    currentVal = val;
                                    break;
                                }
                                case BlueprintVariableType::Bool: {
                                    currentVal = (var.DefaultValue == "true" || var.DefaultValue == "1");
                                    break;
                                }
                                case BlueprintVariableType::Vector3: {
                                    float x = 0.0f, y = 0.0f, z = 0.0f;
                                    if (!var.DefaultValue.empty()) {
                                        sscanf(var.DefaultValue.c_str(), "%f,%f,%f", &x, &y, &z);
                                    }
                                    currentVal = glm::vec3(x, y, z);
                                    break;
                                }
                                case BlueprintVariableType::String:
                                default: {
                                    currentVal = var.DefaultValue;
                                    break;
                                }
                            }
                        }

                        if (std::holds_alternative<float>(currentVal)) {
                            varWidget = SNew(SNumberField).value(std::get<float>(currentVal)).onValueChanged([entID, varName](float v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                                    comp.PropertyOverrides[varName] = v;
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (std::holds_alternative<int>(currentVal)) {
                            varWidget = SNew(SNumberField).value((float)std::get<int>(currentVal)).onValueChanged([entID, varName](float v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                                    comp.PropertyOverrides[varName] = (int)v;
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (std::holds_alternative<bool>(currentVal)) {
                            varWidget = SNew(SCheckbox).isChecked(std::get<bool>(currentVal)).onChanged([entID, varName](bool v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                                    comp.PropertyOverrides[varName] = v;
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (std::holds_alternative<glm::vec3>(currentVal)) {
                            varWidget = SNew(SVectorInput).value(std::get<glm::vec3>(currentVal)).onValueChanged([entID, varName](const glm::vec3& v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                                    comp.PropertyOverrides[varName] = v;
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (std::holds_alternative<glm::vec4>(currentVal)) {
                            varWidget = SNew(SColorPicker).color(std::get<glm::vec4>(currentVal)).onColorChanged([entID, varName](const glm::vec4& v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                                    comp.PropertyOverrides[varName] = v;
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                                }
                            });
                        }

                        if (varWidget) {
                            *varContainer << SNew(SHorizontalBox) + hSlot().basis(100).vCenter()[SNew(SLabel).text(varName)] + hSlot().fill()[varWidget].autoHeight();
                            editableVarCount++;
                        }
                    }
                    if (editableVarCount > 0) {
                        *bpSection << SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(1)[SNew(SSpacer).height(1)].autoHeight();
                        *bpSection << vSlot().autoHeight()[varContainer];
                    }
                }
            }

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[SNew(STextBlock).text("Blueprint").bold().fontSize(13)]
                    + vSlot().autoHeight()[bpSection]
                ]
            ;
        }
    }

    void BlueprintCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        std::weak_ptr<Scene> weakScene = scene;
        auto activeScene = DetailEditUtils::ResolveScene(weakScene);
        if (!activeScene || entities.empty()) return;

        auto& reg = activeScene->GetRegistry();
        std::vector<entt::entity> validEntities;
        for (entt::entity e : entities) {
            if (reg.valid(e) && reg.all_of<BlueprintComponent>(e)) validEntities.push_back(e);
        }
        if (validEntities.empty()) return;

        const auto& firstBc = reg.get<BlueprintComponent>(validEntities.front());
        bool sameAsset = true;
        for (size_t i = 1; i < validEntities.size(); ++i) {
            const auto& otherBc = reg.get<BlueprintComponent>(validEntities[i]);
            if (otherBc.BlueprintAsset != firstBc.BlueprintAsset || otherBc.BlueprintName != firstBc.BlueprintName) {
                sameAsset = false;
                break;
            }
        }

        auto bpCombo = SNew(SComboBox);
        bpCombo->addItem("(None)");
        int selectedIdx = 0;
        std::vector<AssetMetadata> bpAssets = AssetRegistry::GetAssetsOfType(AssetType::Blueprint);
        if (sameAsset) {
            for (size_t i = 0; i < bpAssets.size(); ++i) {
                const auto& meta = bpAssets[i];
                std::string stem = std::filesystem::path(meta.FilePath).stem().string();
                bpCombo->addItem(stem.empty() ? meta.FilePath : stem);
                if (firstBc.BlueprintAsset != 0 && meta.Handle == firstBc.BlueprintAsset) {
                    selectedIdx = static_cast<int>(i + 1);
                } else if (firstBc.BlueprintAsset == 0 && !firstBc.BlueprintName.empty() && stem == firstBc.BlueprintName) {
                    selectedIdx = static_cast<int>(i + 1);
                }
            }
            bpCombo->selectIndex(selectedIdx);
        } else {
            bpCombo->addItem("<Multiple Blueprints>");
            for (const auto& meta : bpAssets) {
                std::string stem = std::filesystem::path(meta.FilePath).stem().string();
                bpCombo->addItem(stem.empty() ? meta.FilePath : stem);
            }
            bpCombo->selectIndex(1);
        }

        bpCombo->onSelectionChanged([weakScene, validEntities, bpAssets, sameAsset, editor](int index, const FComboBoxItem& item) {
            if (!sameAsset && index == 1) return; // <Multiple Blueprints> sentinel
            int assetIdx = sameAsset ? (index - 1) : (index - 2);
            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                DetailEditUtils::MultiEditSession<BlueprintComponent> session;
                session.CaptureIfIdle(s, validEntities);
                auto& r = s->GetRegistry();
                for (entt::entity e : validEntities) {
                    if (!r.valid(e) || !r.all_of<BlueprintComponent>(e)) continue;
                    auto& comp = r.get<BlueprintComponent>(e);
                    if (index == 0) {
                        comp.BlueprintName.clear();
                        comp.BlueprintAsset = 0;
                    } else if (assetIdx >= 0 && assetIdx < static_cast<int>(bpAssets.size())) {
                        const auto& meta = bpAssets[assetIdx];
                        comp.BlueprintName = std::filesystem::path(meta.FilePath).stem().string();
                        comp.BlueprintAsset = meta.Handle ? meta.Handle : AssetManager::ImportAsset(meta.FilePath);
                    }
                    r.patch<BlueprintComponent>(e);
                }
                session.CommitAndReset(s, "Multi-Edit Blueprint Asset");
                DetailsPanel::Refresh(editor);
            }
        });

        auto bpSection = SNew(SVerticalBox).spacing(8);
        *bpSection << SNew(SHorizontalBox) + hSlot().fill()[bpCombo].autoHeight();

        auto resolveVarValue = [](const BlueprintComponent& bc, const BlueprintVariable& var) -> BPVariant {
            auto it = bc.PropertyOverrides.find(var.Name);
            if (it != bc.PropertyOverrides.end()) {
                return it->second;
            }
            switch (var.Type) {
                case BlueprintVariableType::Float: {
                    float val = 0.0f;
                    if (!var.DefaultValue.empty()) { try { val = std::stof(var.DefaultValue); } catch (...) {} }
                    return val;
                }
                case BlueprintVariableType::Int: {
                    int val = 0;
                    if (!var.DefaultValue.empty()) { try { val = std::stoi(var.DefaultValue); } catch (...) {} }
                    return val;
                }
                case BlueprintVariableType::Bool:
                    return (var.DefaultValue == "true" || var.DefaultValue == "1");
                case BlueprintVariableType::Vector3: {
                    float x = 0.0f, y = 0.0f, z = 0.0f;
                    if (!var.DefaultValue.empty()) sscanf(var.DefaultValue.c_str(), "%f,%f,%f", &x, &y, &z);
                    return glm::vec3(x, y, z);
                }
                case BlueprintVariableType::String:
                default:
                    return var.DefaultValue;
            }
        };

        auto variantsEqual = [](const BPVariant& a, const BPVariant& b) -> bool {
            if (a.index() != b.index()) return false;
            if (std::holds_alternative<float>(a)) return std::abs(std::get<float>(a) - std::get<float>(b)) <= 1e-4f;
            if (std::holds_alternative<int>(a)) return std::get<int>(a) == std::get<int>(b);
            if (std::holds_alternative<bool>(a)) return std::get<bool>(a) == std::get<bool>(b);
            if (std::holds_alternative<glm::vec3>(a)) return glm::length(std::get<glm::vec3>(a) - std::get<glm::vec3>(b)) <= 1e-4f;
            if (std::holds_alternative<glm::vec4>(a)) return glm::length(std::get<glm::vec4>(a) - std::get<glm::vec4>(b)) <= 1e-4f;
            if (std::holds_alternative<std::string>(a)) return std::get<std::string>(a) == std::get<std::string>(b);
            return a == b;
        };

        if (sameAsset && firstBc.BlueprintAsset) {
            auto bpAsset = AssetManager::GetAsset<AssetType::Blueprint>(firstBc.BlueprintAsset);
            if (bpAsset) {
                auto varContainer = SNew(SVerticalBox).spacing(6);
                int editableVarCount = 0;
                for (const auto& var : bpAsset->Variables) {
                    if (!var.IsInstanceEditable) continue;
                    std::string varName = var.Name;
                    BPVariant firstVal = resolveVarValue(firstBc, var);
                    bool isMixed = false;
                    for (size_t i = 1; i < validEntities.size(); ++i) {
                        BPVariant otherVal = resolveVarValue(reg.get<BlueprintComponent>(validEntities[i]), var);
                        if (!variantsEqual(firstVal, otherVal)) {
                            isMixed = true;
                            break;
                        }
                    }

                    auto applyOverrideLive = [varName](const std::shared_ptr<Scene>& s, const std::vector<entt::entity>& ids, const BPVariant& val) {
                        auto& r = s->GetRegistry();
                        for (entt::entity e : ids) {
                            if (r.valid(e) && r.all_of<BlueprintComponent>(e)) {
                                r.get<BlueprintComponent>(e).PropertyOverrides[varName] = val;
                                r.patch<BlueprintComponent>(e);
                            }
                        }
                    };

                    Ref<Engivix::UI::SWidget> varWidget;
                    if (std::holds_alternative<float>(firstVal)) {
                        auto session = std::make_shared<DetailEditUtils::MultiEditSession<BlueprintComponent>>();
                        varWidget = SNew(SNumberField).value(std::get<float>(firstVal))
                            .onValueChanged([weakScene, validEntities, applyOverrideLive, session](float v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                }
                            })
                            .onValueCommitted([weakScene, validEntities, applyOverrideLive, session, varName](float v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                    session->CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            });
                    } else if (std::holds_alternative<int>(firstVal)) {
                        auto session = std::make_shared<DetailEditUtils::MultiEditSession<BlueprintComponent>>();
                        auto intField = SNew(SNumberField).value((float)std::get<int>(firstVal))
                            .onValueChanged([weakScene, validEntities, applyOverrideLive, session](float v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, static_cast<int>(std::round(v)));
                                }
                            })
                            .onValueCommitted([weakScene, validEntities, applyOverrideLive, session, varName](float v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, static_cast<int>(std::round(v)));
                                    session->CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            }).widget;
                        intField->type(SNumberField::EType::Integer);
                        varWidget = intField;
                    } else if (std::holds_alternative<bool>(firstVal)) {
                        varWidget = SNew(SCheckbox).isChecked(std::get<bool>(firstVal))
                            .onChanged([weakScene, validEntities, applyOverrideLive, varName](bool v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    DetailEditUtils::MultiEditSession<BlueprintComponent> session;
                                    session.CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                    session.CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            });
                    } else if (std::holds_alternative<glm::vec3>(firstVal)) {
                        auto session = std::make_shared<DetailEditUtils::MultiEditSession<BlueprintComponent>>();
                        varWidget = SNew(SVectorInput).value(std::get<glm::vec3>(firstVal))
                            .onValueChanged([weakScene, validEntities, applyOverrideLive, session](const glm::vec3& v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                }
                            })
                            .onValueCommitted([weakScene, validEntities, applyOverrideLive, session, varName](const glm::vec3& v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                    session->CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            });
                    } else if (std::holds_alternative<glm::vec4>(firstVal)) {
                        varWidget = SNew(SColorPicker).color(std::get<glm::vec4>(firstVal))
                            .onColorChanged([weakScene, validEntities, applyOverrideLive, varName](const glm::vec4& v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    DetailEditUtils::MultiEditSession<BlueprintComponent> session;
                                    session.CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                    session.CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            });
                    } else if (std::holds_alternative<std::string>(firstVal)) {
                        varWidget = SNew(SEditableText).text(isMixed ? std::string("<Multiple Values>") : std::get<std::string>(firstVal))
                            .onTextCommitted([weakScene, validEntities, applyOverrideLive, varName](const std::string& txt) {
                                if (txt == "<Multiple Values>") return;
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    DetailEditUtils::MultiEditSession<BlueprintComponent> session;
                                    session.CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, txt);
                                    session.CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            });
                    }

                    if (varWidget) {
                        auto lbl = SNew(SLabel)
                            .text(isMixed ? (varName + " *") : varName)
                            .color(isMixed ? glm::vec4(0.95f, 0.75f, 0.25f, 1.0f) : editor::EditorColors::TextSecondary);
                        *varContainer << SNew(SHorizontalBox) + hSlot().basis(100).vCenter()[lbl] + hSlot().fill()[varWidget].autoHeight();
                        editableVarCount++;
                    }
                }
                if (editableVarCount > 0) {
                    *bpSection << SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(1)[SNew(SSpacer).height(1)].autoHeight();
                    *bpSection << vSlot().autoHeight()[varContainer];
                }
            }
        }

        *detailsContent <<
            SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
            [
                SNew(SVerticalBox).spacing(8)
                + vSlot().autoHeight()[SNew(STextBlock).text("Blueprint (" + std::to_string(validEntities.size()) + " selected)").bold().fontSize(13)]
                + vSlot().autoHeight()[bpSection]
            ];
    }

    void AddComponentCustomization::ShowMenu(Entity entity, EditorUI* editor, Ref<Engivix::UI::SWidget> anchor) {
        using namespace Engivix::UI;
        if (!entity) return;
        entt::entity entID = entity.GetHandle();
        if (auto scene = Application::Get().GetActiveScene()) {
            auto menu = SNew(SMenu);
            if (!entity.HasComponent<MeshRendererComponent>()) menu->addItem("Mesh Renderer", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<MeshRendererComponent>(); DetailsPanel::Refresh(editor); } }, "outliner_ob_mesh");
            if (!entity.HasComponent<SpriteRendererComponent>()) menu->addItem("Sprite Renderer", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<SpriteRendererComponent>(glm::vec4{1,1,1,1}); DetailsPanel::Refresh(editor); } }, "image");
            if (!entity.HasComponent<CameraComponent>()) menu->addItem("Camera", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<CameraComponent>(); DetailsPanel::Refresh(editor); } }, "outliner_ob_camera");
            if (!entity.HasComponent<DirectionalLightComponent>()) menu->addItem("Directional Light", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<DirectionalLightComponent>(); DetailsPanel::Refresh(editor); } }, "light_sun");
            if (!entity.HasComponent<PointLightComponent>()) menu->addItem("Point Light", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<PointLightComponent>(); DetailsPanel::Refresh(editor); } }, "light_point");
            if (!entity.HasComponent<PostProcessVolumeComponent>()) menu->addItem("PostProcess Volume", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { auto& comp = Entity{entID, s.get()}.AddComponent<PostProcessVolumeComponent>(); comp.Unbound = true; DetailsPanel::Refresh(editor); } }, "volume_data");
            if (!entity.HasComponent<SkySphereComponent>()) menu->addItem("Sky Atmosphere", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<SkySphereComponent>(); DetailsPanel::Refresh(editor); } }, "mat_sphere_sky");
            if (!entity.HasComponent<ReflectionProbeComponent>()) menu->addItem("Reflection Probe", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<ReflectionProbeComponent>(); DetailsPanel::Refresh(editor); } }, "lightprobe_cubemap");
            if (!entity.HasComponent<NativeScriptComponent>()) menu->addItem("Script", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<NativeScriptComponent>(); DetailsPanel::Refresh(editor); } }, "file-code");
            if (!entity.HasComponent<UIComponent>()) menu->addItem("UI Component", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<UIComponent>(); DetailsPanel::Refresh(editor); } }, "layout");
            if (!entity.HasComponent<BlueprintComponent>()) menu->addItem("Blueprint", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<BlueprintComponent>(); DetailsPanel::Refresh(editor); } }, "nodetree");
            if (!entity.HasComponent<AttributeSetComponent>()) menu->addItem("Attribute Set", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<AttributeSetComponent>(); DetailsPanel::Refresh(editor); } }, "sliders");
            if (!entity.HasComponent<BehaviorTreeComponent>()) menu->addItem("Behavior Tree", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<BehaviorTreeComponent>(); DetailsPanel::Refresh(editor); } }, "workflow");
            if (!entity.HasComponent<AudioSourceComponent>()) menu->addItem("Audio Source", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<AudioSourceComponent>(); DetailsPanel::Refresh(editor); } }, "outliner_ob_speaker");
            if (!entity.HasComponent<AudioListenerComponent>()) menu->addItem("Audio Listener", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<AudioListenerComponent>(); DetailsPanel::Refresh(editor); } }, "speaker");

            Ref<Engivix::UI::SMenu> physicsMenu = SNew(SMenu);
            if (!entity.HasComponent<RigidbodyComponent>()) physicsMenu->addItem("Rigidbody 3D", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<RigidbodyComponent>(); DetailsPanel::Refresh(editor); } }, "rigidbody");
            if (!entity.HasComponent<CapsuleColliderComponent>()) physicsMenu->addItem("Capsule Collider", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<CapsuleColliderComponent>(); DetailsPanel::Refresh(editor); } }, "mesh_capsule");
            if (!entity.HasComponent<BoxColliderComponent>()) physicsMenu->addItem("Box Collider", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<BoxColliderComponent>(); DetailsPanel::Refresh(editor); } }, "mesh_cube");
            if (!entity.HasComponent<SphereColliderComponent>()) physicsMenu->addItem("Sphere Collider", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<SphereColliderComponent>(); DetailsPanel::Refresh(editor); } }, "mesh_uvsphere");
            if (!entity.HasComponent<MeshColliderComponent>()) physicsMenu->addItem("Mesh Collider", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<MeshColliderComponent>(); DetailsPanel::Refresh(editor); } }, "outliner_ob_mesh");
            if (!entity.HasComponent<CharacterMovementComponent>()) physicsMenu->addItem("Character Movement", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<CharacterMovementComponent>(); DetailsPanel::Refresh(editor); } }, "armature_data");

            auto physicsItem = Engivix::CreateRef<Engivix::UI::SMenuItem>();
            physicsItem->label("Physics");
            physicsItem->icon("physics");
            physicsItem->submenu(physicsMenu);
            menu->addItem(physicsItem);

            if (anchor) { menu->show(anchor); } else { menu->show(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition()); }
        }
    }

    void AddComponentCustomization::Draw(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        // Handled at top in UE5 Actor Header banner
    }

    void CapsuleColliderCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<CapsuleColliderComponent>()) {
            auto& cc = entity.GetComponent<CapsuleColliderComponent>();
            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[ SNew(STextBlock).text("Capsule Collider").bold().fontSize(13) ]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Radius") ] + hSlot().fill()[
                        BindProperty<CapsuleColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &CapsuleColliderComponent::Radius)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Height") ] + hSlot().fill()[
                        BindProperty<CapsuleColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &CapsuleColliderComponent::Height)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Friction") ] + hSlot().fill()[
                        BindProperty<CapsuleColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &CapsuleColliderComponent::Friction)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Restitution") ] + hSlot().fill()[
                        BindProperty<CapsuleColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &CapsuleColliderComponent::Restitution)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Is Trigger") ] + hSlot().fill()[
                        BindProperty<CapsuleColliderComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &CapsuleColliderComponent::IsTrigger)
                    ]]
                ]
            ;
        }
    }

    void BoxColliderCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<BoxColliderComponent>()) {
            auto& bc = entity.GetComponent<BoxColliderComponent>();
            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[ SNew(STextBlock).text("Box Collider").bold().fontSize(13) ]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Offset") ] + hSlot().fill()[
                        BindProperty<BoxColliderComponent>(SNew(SVectorInput).components(SVectorInput::EComponents::XYZ), Application::Get().GetActiveScene(), entID, &BoxColliderComponent::Offset)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Size") ] + hSlot().fill()[
                        BindProperty<BoxColliderComponent>(SNew(SVectorInput).components(SVectorInput::EComponents::XYZ), Application::Get().GetActiveScene(), entID, &BoxColliderComponent::Size)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Friction") ] + hSlot().fill()[
                        BindProperty<BoxColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &BoxColliderComponent::Friction)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Restitution") ] + hSlot().fill()[
                        BindProperty<BoxColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &BoxColliderComponent::Restitution)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Is Trigger") ] + hSlot().fill()[
                        BindProperty<BoxColliderComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &BoxColliderComponent::IsTrigger)
                    ]]
                ]
            ;
        }
    }

    void SphereColliderCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<SphereColliderComponent>()) {
            auto& sc = entity.GetComponent<SphereColliderComponent>();
            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[ SNew(STextBlock).text("Sphere Collider").bold().fontSize(13) ]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Offset") ] + hSlot().fill()[
                        BindProperty<SphereColliderComponent>(SNew(SVectorInput).components(SVectorInput::EComponents::XYZ), Application::Get().GetActiveScene(), entID, &SphereColliderComponent::Offset)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Radius") ] + hSlot().fill()[
                        BindProperty<SphereColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &SphereColliderComponent::Radius)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Friction") ] + hSlot().fill()[
                        BindProperty<SphereColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &SphereColliderComponent::Friction)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Restitution") ] + hSlot().fill()[
                        BindProperty<SphereColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &SphereColliderComponent::Restitution)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Is Trigger") ] + hSlot().fill()[
                        BindProperty<SphereColliderComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &SphereColliderComponent::IsTrigger)
                    ]]
                ]
            ;
        }
    }

    void ReflectionProbeCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<ReflectionProbeComponent>()) {
            auto& rpc = entity.GetComponent<ReflectionProbeComponent>();
            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[ SNew(STextBlock).text("Reflection Probe").bold().fontSize(13) ]
                    + vSlot().autoHeight()[ 
                        SNew(SHorizontalBox)
                        + hSlot().basis(100).vCenter()[SNew(SLabel).text("Resolution")]
                        + hSlot().fill()[SNew(SNumberField).value(rpc.Resolution).onValueChanged([entID, editor](float v){ if(auto s = Application::Get().GetActiveScene()) { auto comp = s->GetRegistry().get<ReflectionProbeComponent>(entID); comp.Resolution = v; CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<ReflectionProbeComponent>>(s, entID, comp)); } })]
                    ]
                    + vSlot().autoHeight()[
                        SNew(SButton).padding(4)[SNew(STextBlock).text("Bake / Capture").fontSize(11)]
                        .onClicked([entID, editor]() {
                            if (auto s = Application::Get().GetActiveScene()) {
                                auto& comp = s->GetRegistry().get<ReflectionProbeComponent>(entID);
                                if (!comp.CapturedProbe || comp.CapturedProbe->GetWidth() != (uint32_t)comp.Resolution) {
                                    comp.CapturedProbe = CreateRef<TextureCube>((uint32_t)comp.Resolution);
                                }
                                glm::vec3 pos(0.0f);
                                if (s->GetRegistry().all_of<TransformComponent>(entID)) {
                                    pos = s->GetRegistry().get<TransformComponent>(entID).Translation;
                                }
                                Renderer3D::CaptureReflectionProbe(pos, s.get(), comp.CapturedProbe);
                            }
                        })
                    ]
                ]
            ;
        }
    }

    void AttributeSetCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        
        if (entity.HasComponent<AttributeSetComponent>()) {
            auto& asc = entity.GetComponent<AttributeSetComponent>();
            auto container = SNew(SVerticalBox).spacing(8);

            *container << vSlot().autoHeight()[ SNew(STextBlock).text("Gameplay Attribute Set").bold().fontSize(13) ];

            // Render each attribute row
            for (auto& [type, val] : asc.Attributes) {
                auto row = SNew(SHorizontalBox).spacing(8);
                
                // Attribute Name Label
                *row << hSlot().basis(100).vCenter()[SNew(SLabel).text(type).bold()];
                
                // Base Value Editor
                auto baseField = SNew(SNumberField).value(val.BaseValue)
                    .onValueChanged([entID, type, editor](float v) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<AttributeSetComponent>(entID);
                            comp.SetBaseValue(type, v);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AttributeSetComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor); // Recalculate and refresh instantly!
                        }
                    });
                baseField->widthOverride(60.0f);
                *row << hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Base:").fontSize(10).color(editor::EditorColors::TextSecondary)]
                     << hSlot().autoWidth().vCenter()[baseField];

                // Current Value Display (Read-Only)
                *row << hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Current:").fontSize(10).color(editor::EditorColors::TextSecondary)]
                     << hSlot().autoWidth().vCenter()[
                         SNew(STextBlock).text(std::to_string((int)val.CurrentValue)).bold().color(glm::vec4(0.2f, 0.8f, 0.2f, 1.0f)).fontSize(11)
                     ];

                // Delete Attribute Button
                auto deleteBtn = SNew(SButton).text("X").padding(6, 2)
                    .onClicked([entID, type, editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<AttributeSetComponent>(entID);
                            comp.Attributes.erase(type);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AttributeSetComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    });
                *row << hSlot().fill() // Spacer
                     << hSlot().autoWidth().vCenter()[deleteBtn];

                *container << vSlot().autoHeight()[row];
            }

            // "Add Attribute" Button Row
            auto addRow = SNew(SHorizontalBox).spacing(8);
            auto addBtn = SNew(SButton).padding(8, 4)[SNew(STextBlock).text("+ Add Attribute").fontSize(11)]
                .onClicked([entID, editor]() {
                    auto namePtr = std::make_shared<std::string>("NewAttribute");
                    auto basePtr = std::make_shared<float>(100.0f);
                    
                    Ref<SFormDialog> dialog;
                    SAssignNew(dialog, SFormDialog);
                    dialog->construct();
                    dialog->title("Add Custom Attribute").size({340, 230});

                    auto nameEdit = SNew(SEditableText).text("NewAttribute").onTextChanged([namePtr](const std::string& v){ *namePtr = v; });
                    auto baseField = SNew(SNumberField).value(100.0f).onValueChanged([basePtr](float v){ *basePtr = v; });

                    dialog->addInputSection("Name:", nameEdit);
                    dialog->addInputSection("Initial Base:", baseField);
                    dialog->addAction("Cancel", [dialog]() { dialog->close(false); });
                    dialog->addAction("Add", [dialog, entID, namePtr, basePtr, editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<AttributeSetComponent>(entID);
                            comp.SetBaseValue(*namePtr, *basePtr);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AttributeSetComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                        dialog->close(true);
                    });
                    dialog->show();
                });
            *addRow << hSlot().fill() << hSlot().autoWidth()[addBtn];
            *container << vSlot().autoHeight().padding(0, 10, 0, 0)[addRow];

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [container];
        }
    }

    void AttributeSetCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        std::weak_ptr<Scene> weakScene = scene;
        auto activeScene = DetailEditUtils::ResolveScene(weakScene);
        if (!activeScene || entities.empty()) return;

        auto& reg = activeScene->GetRegistry();
        std::vector<entt::entity> validEntities;
        for (entt::entity e : entities) {
            if (reg.valid(e) && reg.all_of<AttributeSetComponent>(e)) validEntities.push_back(e);
        }
        if (validEntities.empty()) return;

        const auto& firstAsc = reg.get<AttributeSetComponent>(validEntities.front());
        auto container = SNew(SVerticalBox).spacing(8);
        *container << vSlot().autoHeight()[
            SNew(STextBlock).text("Gameplay Attribute Set (" + std::to_string(validEntities.size()) + " selected)").bold().fontSize(13)
        ];

        for (const auto& [attrName, firstVal] : firstAsc.Attributes) {
            bool allHaveAttr = true;
            bool isMixed = false;
            for (size_t i = 1; i < validEntities.size(); ++i) {
                const auto& otherAttrs = reg.get<AttributeSetComponent>(validEntities[i]).Attributes;
                auto it = otherAttrs.find(attrName);
                if (it == otherAttrs.end()) {
                    allHaveAttr = false;
                    break;
                }
                if (std::abs(it->second.BaseValue - firstVal.BaseValue) > 1e-4f) {
                    isMixed = true;
                }
            }
            if (!allHaveAttr) continue;

            auto session = std::make_shared<DetailEditUtils::MultiEditSession<AttributeSetComponent>>();
            auto applyBase = [attrName](const std::shared_ptr<Scene>& s, const std::vector<entt::entity>& ids, float v) {
                auto& r = s->GetRegistry();
                for (entt::entity e : ids) {
                    if (r.valid(e) && r.all_of<AttributeSetComponent>(e)) {
                        r.get<AttributeSetComponent>(e).SetBaseValue(attrName, v);
                        r.patch<AttributeSetComponent>(e);
                    }
                }
            };

            auto baseField = SNew(SNumberField).value(firstVal.BaseValue)
                .onValueChanged([weakScene, validEntities, applyBase, session](float v) {
                    if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                        session->CaptureIfIdle(s, validEntities);
                        applyBase(s, validEntities, v);
                    }
                })
                .onValueCommitted([weakScene, validEntities, applyBase, session, attrName](float v) {
                    if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                        session->CaptureIfIdle(s, validEntities);
                        applyBase(s, validEntities, v);
                        session->CommitAndReset(s, "Multi-Edit Attribute " + attrName);
                    }
                });
            baseField->widthOverride(60.0f);

            auto row = SNew(SHorizontalBox).spacing(8);
            *row << hSlot().basis(100).vCenter()[
                SNew(SLabel)
                    .text(isMixed ? (attrName + " *") : attrName)
                    .bold()
                    .color(isMixed ? glm::vec4(0.95f, 0.75f, 0.25f, 1.0f) : editor::EditorColors::TextPrimary)
            ]
            << hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Base:").fontSize(10).color(editor::EditorColors::TextSecondary)]
            << hSlot().autoWidth().vCenter()[baseField];
            *container << vSlot().autoHeight()[row];
        }

        *detailsContent <<
            SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
            [container];
    }

    void AudioSourceCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();

        if (entity.HasComponent<AudioSourceComponent>()) {
            auto& asc = entity.GetComponent<AudioSourceComponent>();
            auto container = SNew(SVerticalBox).spacing(8);

            *container << vSlot().autoHeight()[ SNew(STextBlock).text("Audio Source").bold().fontSize(13) ];

            // Sound Path Row
            auto pathRow = SNew(SHorizontalBox).spacing(8);
            *pathRow << hSlot().basis(80).vCenter()[SNew(SLabel).text("Sound Path").bold()]
                     << hSlot().fill().vCenter()[SNew(SEditableText).text(asc.SoundPath).onTextCommitted([entID, editor](const std::string& val) {
                         if (auto scene = Application::Get().GetActiveScene()) {
                             auto& comp = scene->GetRegistry().get<AudioSourceComponent>(entID);
                             comp.SoundPath = val;
                             DetailsPanel::Refresh(editor);
                         }
                     })];
            *container << vSlot().autoHeight()[pathRow];

            // 3D Attenuation Min Distance Row
            auto minDistRow = SNew(SHorizontalBox).spacing(8);
            *minDistRow << hSlot().basis(80).vCenter()[SNew(SLabel).text("Min Distance").bold()]
                        << hSlot().fill().vCenter()[
                            BindProperty<AudioSourceComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &AudioSourceComponent::MinDistance, [editor](){ DetailsPanel::Refresh(editor); })
                        ];
            *container << vSlot().autoHeight()[minDistRow];

            // 3D Attenuation Max Distance Row
            auto maxDistRow = SNew(SHorizontalBox).spacing(8);
            *maxDistRow << hSlot().basis(80).vCenter()[SNew(SLabel).text("Max Distance").bold()]
                        << hSlot().fill().vCenter()[
                            BindProperty<AudioSourceComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &AudioSourceComponent::MaxDistance, [editor](){ DetailsPanel::Refresh(editor); })
                        ];
            *container << vSlot().autoHeight()[maxDistRow];

            // Playing & Looping Checkboxes Row
            auto checkRow = SNew(SHorizontalBox).spacing(8);
            auto loopCheck = BindProperty<AudioSourceComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &AudioSourceComponent::IsLooping, [editor](){ DetailsPanel::Refresh(editor); });
            auto playCheck = BindProperty<AudioSourceComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &AudioSourceComponent::IsPlaying, [editor](){ DetailsPanel::Refresh(editor); });

            *checkRow << hSlot().autoWidth().vCenter()[SNew(SLabel).text("Looping")]
                      << hSlot().autoWidth().vCenter()[loopCheck]
                      << hSlot().autoWidth().vCenter().p(20, 0, 0, 0)[SNew(SLabel).text("Playing")]
                      << hSlot().autoWidth().vCenter()[playCheck];
            *container << vSlot().autoHeight()[checkRow];

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [container];
        }
    }

    void AudioSourceCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<AudioSourceComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

}

