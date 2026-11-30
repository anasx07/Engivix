#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"

#include <vector>
#include <string>
#include <memory>
#include <algorithm>
#include <entt/entt.hpp>

namespace Engivix {

    class ENG_EDITOR_CORE_API FEntityDragDropOp : public Engivix::UI::FDragDropOperation {
    public:
        FEntityDragDropOp() {
            setTag("EntityDragDrop");
        }

        static std::shared_ptr<FEntityDragDropOp> Create(
            const std::vector<entt::entity>& entities,
            const std::string& label,
            const std::string& icon = "box"
        ) {
            using namespace Engivix::UI;
            auto op = std::make_shared<FEntityDragDropOp>();
            op->m_Entities = entities;
            op->m_Label = label;
            op->m_Icon = icon;
            op->setPayload(entities);

            // Construct UE5-style floating visual decorator badge
            op->m_FeedbackText = SNew(STextBlock)
                .text("Drag to Reparent or Detach")
                .fontSize(11)
                .color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f));

            op->m_StatusIcon = SNew(SIcon)
                .iconName("link")
                .size(13.0f)
                .color(glm::vec4(0.35f, 0.85f, 0.45f, 1.0f));

            std::string displayTitle = label;
            if (entities.size() > 1) {
                displayTitle = label + " (+" + std::to_string(entities.size() - 1) + " actors)";
            }

            auto contentBox = SNew(SHorizontalBox)
                + hSlot().autoWidth().vCenter().padding(FMargin{0, 0, 6, 0})
                    [SNew(SIcon).iconName(icon.empty() ? "box" : icon).size(14.0f).color(glm::vec4(0.35f, 0.75f, 1.0f, 1.0f))]
                + hSlot().autoWidth().vCenter().padding(FMargin{0, 0, 8, 0})
                    [SNew(STextBlock).text(displayTitle).fontSize(11).color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))]
                + hSlot().autoWidth().vCenter().padding(FMargin{0, 0, 5, 0})
                    [op->m_StatusIcon]
                + hSlot().autoWidth().vCenter()
                    [op->m_FeedbackText];

            op->m_Container = SNew(SBorder)
                .backgroundColor(glm::vec4(0.12f, 0.12f, 0.14f, 0.95f))
                .borderColor(glm::vec4(0.25f, 0.55f, 0.95f, 0.85f))
                .borderThickness(1.5f)
                .cornerRadius(6.0f)
                .padding(FMargin{10.0f, 6.0f, 10.0f, 6.0f})
                [contentBox];

            op->setVisualPreview(op->m_Container);
            return op;
        }

        static std::shared_ptr<FEntityDragDropOp> Create(
            entt::entity entity,
            const std::string& label,
            const std::string& icon = "box"
        ) {
            return Create(std::vector<entt::entity>{ entity }, label, icon);
        }

        static bool IsEntityDrag(const std::shared_ptr<Engivix::UI::FDragDropOperation>& op) {
            return op && (op->getTag() == "EntityDragDrop" || op->isPayloadType<std::vector<entt::entity>>());
        }

        const std::vector<entt::entity>& GetEntities() const { return m_Entities; }
        entt::entity GetPrimaryEntity() const { return m_Entities.empty() ? entt::null : m_Entities.front(); }
        const std::string& GetLabel() const { return m_Label; }
        const std::string& GetIcon() const { return m_Icon; }

        bool ContainsEntity(entt::entity e) const {
            return std::find(m_Entities.begin(), m_Entities.end(), e) != m_Entities.end();
        }

        bool CanParentTo(entt::entity potentialParent, Scene* scene) const {
            if (!scene) return false;

            // Empty space / entt::null means unparent to root (always valid)
            if (potentialParent == entt::null) {
                return true;
            }

            if (!scene->GetRegistry().valid(potentialParent)) return false;

            // Cannot parent to self or any entity inside the dragged group
            if (ContainsEntity(potentialParent)) return false;

            // Cycle check: verify potentialParent is not already a descendant of any dragged entity
            for (auto draggedEntity : m_Entities) {
                if (!scene->GetRegistry().valid(draggedEntity)) continue;

                auto current = potentialParent;
                while (current != entt::null && scene->GetRegistry().valid(current)) {
                    if (current == draggedEntity) {
                        return false; // Cycle detected: potentialParent is a descendant of draggedEntity
                    }
                    if (scene->GetRegistry().all_of<RelationshipComponent>(current)) {
                        current = scene->GetRegistry().get<RelationshipComponent>(current).Parent;
                    } else {
                        break;
                    }
                }
            }

            return true;
        }

        void SetFeedback(const std::string& text, bool isValid = true) {
            if (m_FeedbackText) {
                m_FeedbackText->text(text);
                m_FeedbackText->color(isValid ? glm::vec4(0.85f, 0.85f, 0.85f, 1.0f) : glm::vec4(0.95f, 0.35f, 0.35f, 1.0f));
            }
            if (m_StatusIcon) {
                m_StatusIcon->iconName(isValid ? "link" : "slash");
                m_StatusIcon->color(isValid ? glm::vec4(0.35f, 0.85f, 0.45f, 1.0f) : glm::vec4(0.95f, 0.3f, 0.3f, 1.0f));
            }
            if (m_Container) {
                m_Container->borderColor(isValid ? glm::vec4(0.25f, 0.55f, 0.95f, 0.85f) : glm::vec4(0.85f, 0.25f, 0.25f, 0.85f));
            }
        }

    private:
        std::vector<entt::entity> m_Entities;
        std::string m_Label;
        std::string m_Icon;

        Ref<Engivix::UI::STextBlock> m_FeedbackText;
        Ref<Engivix::UI::SIcon> m_StatusIcon;
        Ref<Engivix::UI::SBorder> m_Container;
    };

} // namespace Engivix
