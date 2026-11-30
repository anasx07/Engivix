#include "Engivix/Gameplay/Combat/HurtboxComponent.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include <glm/gtc/matrix_transform.hpp>

namespace Engivix {

    HurtboxComponent::HurtboxComponent() {
        SetupHumanoidHurtboxes();
    }

    void HurtboxComponent::SetupHumanoidHurtboxes() {
        Hurtboxes.clear();

        // 1. Head (Sphere) - Critical 2.5x damage multiplier
        HurtboxShape head;
        head.Name = "Head";
        head.BoneName = "Head";
        head.Part = EBodyPart::Head;
        head.LocalOffset = glm::vec3(0.0f, 0.10f, 0.0f);
        head.Radius = 0.18f;
        head.Height = 0.0f; // Pure sphere
        head.DamageMultiplier = 2.5f;
        head.PoiseDamageMultiplier = 1.5f;
        Hurtboxes.push_back(head);

        // 2. Torso (Capsule) - Base 1.0x damage multiplier
        HurtboxShape torso;
        torso.Name = "Torso";
        torso.BoneName = "Spine";
        torso.Part = EBodyPart::Torso;
        torso.LocalOffset = glm::vec3(0.0f, 0.0f, 0.0f);
        torso.Radius = 0.28f;
        torso.Height = 0.45f;
        torso.DamageMultiplier = 1.0f;
        torso.PoiseDamageMultiplier = 1.0f;
        Hurtboxes.push_back(torso);

        // 3. Left Arm (Capsule) - 0.75x damage multiplier
        HurtboxShape leftArm;
        leftArm.Name = "LeftArm";
        leftArm.BoneName = "LeftArm";
        leftArm.Part = EBodyPart::LeftArm;
        leftArm.LocalOffset = glm::vec3(0.0f, -0.15f, 0.0f);
        leftArm.Radius = 0.12f;
        leftArm.Height = 0.35f;
        leftArm.DamageMultiplier = 0.75f;
        leftArm.PoiseDamageMultiplier = 0.8f;
        Hurtboxes.push_back(leftArm);

        // 4. Right Arm (Capsule) - 0.75x damage multiplier
        HurtboxShape rightArm;
        rightArm.Name = "RightArm";
        rightArm.BoneName = "RightArm";
        rightArm.Part = EBodyPart::RightArm;
        rightArm.LocalOffset = glm::vec3(0.0f, -0.15f, 0.0f);
        rightArm.Radius = 0.12f;
        rightArm.Height = 0.35f;
        rightArm.DamageMultiplier = 0.75f;
        rightArm.PoiseDamageMultiplier = 0.8f;
        Hurtboxes.push_back(rightArm);

        // 5. Left Leg (Capsule) - 0.80x damage multiplier
        HurtboxShape leftLeg;
        leftLeg.Name = "LeftLeg";
        leftLeg.BoneName = "LeftLeg";
        leftLeg.Part = EBodyPart::LeftLeg;
        leftLeg.LocalOffset = glm::vec3(0.0f, -0.20f, 0.0f);
        leftLeg.Radius = 0.14f;
        leftLeg.Height = 0.45f;
        leftLeg.DamageMultiplier = 0.80f;
        leftLeg.PoiseDamageMultiplier = 1.0f;
        Hurtboxes.push_back(leftLeg);

        // 6. Right Leg (Capsule) - 0.80x damage multiplier
        HurtboxShape rightLeg;
        rightLeg.Name = "RightLeg";
        rightLeg.BoneName = "RightLeg";
        rightLeg.Part = EBodyPart::RightLeg;
        rightLeg.LocalOffset = glm::vec3(0.0f, -0.20f, 0.0f);
        rightLeg.Radius = 0.14f;
        rightLeg.Height = 0.45f;
        rightLeg.DamageMultiplier = 0.80f;
        rightLeg.PoiseDamageMultiplier = 1.0f;
        Hurtboxes.push_back(rightLeg);
    }

    bool HurtboxComponent::GetHurtboxWorldSegment(const HurtboxShape& shape, Entity entity, glm::vec3& outStart, glm::vec3& outEnd, float& outRadius) const {
        if (!entity) return false;

        glm::mat4 entityTransform = glm::mat4(1.0f);
        if (entity.HasComponent<TransformComponent>()) {
            entityTransform = entity.GetComponent<TransformComponent>().GetTransform();
        }

        glm::mat4 targetMatrix = entityTransform;
        bool hasBone = false;

        if (entity.HasComponent<AnimatorComponent>() && !shape.BoneName.empty()) {
            const auto& anim = entity.GetComponent<AnimatorComponent>();
            glm::mat4 socketMat(1.0f);
            if (anim.TryGetSocketTransform(shape.BoneName, socketMat)) {
                targetMatrix = entityTransform * socketMat;
                hasBone = true;
            }
        }

        glm::vec3 offset = shape.LocalOffset;
        if (!hasBone) {
            // Humanoid fallback height offsets when no skeletal mesh is attached
            if (shape.Part == EBodyPart::Head) offset += glm::vec3(0.0f, 1.65f, 0.0f);
            else if (shape.Part == EBodyPart::Torso) offset += glm::vec3(0.0f, 1.0f, 0.0f);
            else if (shape.Part == EBodyPart::LeftArm) offset += glm::vec3(-0.40f, 1.15f, 0.0f);
            else if (shape.Part == EBodyPart::RightArm) offset += glm::vec3(0.40f, 1.15f, 0.0f);
            else if (shape.Part == EBodyPart::LeftLeg) offset += glm::vec3(-0.20f, 0.45f, 0.0f);
            else if (shape.Part == EBodyPart::RightLeg) offset += glm::vec3(0.20f, 0.45f, 0.0f);
        }

        glm::vec3 center = glm::vec3(targetMatrix * glm::vec4(offset, 1.0f));
        outRadius = shape.Radius;

        if (shape.Height > 0.001f) {
            glm::vec3 upDir = glm::normalize(glm::vec3(targetMatrix[1]));
            float halfH = shape.Height * 0.5f;
            outStart = center - upDir * halfH;
            outEnd   = center + upDir * halfH;
        } else {
            outStart = center;
            outEnd   = center;
        }

        return true;
    }

}
