#include "Engivix/Gameplay/Combat/MeleeWeaponTracerComponent.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include <algorithm>

namespace Engivix {

    void MeleeWeaponTracerComponent::StartAttack(float duration) {
        IsActive = true;
        AttackDuration = duration;
        AttackTimer = duration;
        HitEntitiesThisSwing.clear();
        MultiHitTimers.clear();
        HasPreviousFrame = false;
        PreviousSamplePositions.clear();
        CurrentSamplePositions.clear();
    }

    void MeleeWeaponTracerComponent::StopAttack() {
        IsActive = false;
        AttackTimer = 0.0f;
        HasPreviousFrame = false;
        HitEntitiesThisSwing.clear();
        MultiHitTimers.clear();
        PreviousSamplePositions.clear();
        CurrentSamplePositions.clear();
    }

    void MeleeWeaponTracerComponent::GetSamplePoints(Entity owner, std::vector<glm::vec3>& outSamples) const {
        outSamples.clear();
        if (!owner) return;

        glm::mat4 entityTransform = glm::mat4(1.0f);
        if (owner.HasComponent<TransformComponent>()) {
            entityTransform = owner.GetComponent<TransformComponent>().GetTransform();
        }

        glm::mat4 weaponMatrix = entityTransform;

        if (owner.HasComponent<AnimatorComponent>() && !SocketBoneName.empty()) {
            const auto& anim = owner.GetComponent<AnimatorComponent>();
            glm::mat4 socketMat(1.0f);
            if (anim.TryGetSocketTransform(SocketBoneName, socketMat)) {
                weaponMatrix = entityTransform * socketMat;
            }
        }

        int sampleCount = std::max(2, 2 + IntermediateSamples);
        outSamples.reserve(sampleCount);

        for (int i = 0; i < sampleCount; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(sampleCount - 1);
            glm::vec3 localPos = glm::mix(BaseOffset, TipOffset, t);
            glm::vec3 worldPos = glm::vec3(weaponMatrix * glm::vec4(localPos, 1.0f));
            outSamples.push_back(worldPos);
        }
    }

}
