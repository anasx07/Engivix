#pragma once
#include "DetailsPanel.h"
#include "DetailCustomizations.h"
#include "Editor/EditorUI.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Engivix/Application.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SSlider.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"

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

}
