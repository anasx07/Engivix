#pragma once
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include <memory>
#include <vector>
#include <entt/entt.hpp>

namespace Engivix {
    class EditorUI;

    class IDetailCustomization {
    public:
        virtual ~IDetailCustomization() = default;

        // Draw properties for a single selected entity
        virtual void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) = 0;

        // Draw properties for multiple selected entities. Override to support multi-edit.
        virtual void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) {
            // Default implementation draws nothing for multi-edit
        }
    };
}
