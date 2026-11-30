#pragma once

#include "Engivix/Scene/Components.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/AI/BehaviorTree.h"
#include "Engivix/Gameplay/Combat/HurtboxComponent.h"
#include "Engivix/Gameplay/Combat/MeleeWeaponTracerComponent.h"
#include "Engivix/Gameplay/Combat/CombatComponent.h"
#include "Engivix/Crowd/CrowdComponents.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"

namespace Engivix {

    template<typename... Components>
    struct ComponentList {};

    using AllComponents = ComponentList<
        IDComponent, TagComponent, TransformComponent, RelationshipComponent,
        CameraComponent, SpriteRendererComponent, MeshRendererComponent,
        DirectionalLightComponent, PointLightComponent,
        NativeScriptComponent, Rigidbody2DComponent, BoxCollider2DComponent,
        RigidbodyComponent, BoxColliderComponent, SphereColliderComponent, CapsuleColliderComponent, MeshColliderComponent, CharacterControllerComponent, CharacterMovementComponent,
        SkySphereComponent, PostProcessVolumeComponent, UIComponent, BlueprintComponent, BlueprintChildComponent, PrefabComponent, PrefabChildComponent, ReflectionProbeComponent,
        GameplayTagComponent, AttributeSetComponent, AbilitySystemComponent, NodePathCacheComponent, SignalConnectionComponent,
        BlackboardComponent, BehaviorTreeComponent, AudioSourceComponent, AudioListenerComponent,
        CameraSpringArmComponent, PhysicsImpactSoundComponent, PhysicalMaterialComponent, NavMeshBoundsComponent, FloatingHealthBarComponent,
        SkeletalMeshComponent, AnimatorComponent, FootIKComponent,
        HurtboxComponent, MeleeWeaponTracerComponent, CombatComponent,
        VelocityComponent, CrowdAgentComponent
    >;

    template<typename Func, typename... Cs>
    void ForEachComponent(ComponentList<Cs...>, Func&& func) {
        (func.template operator()<Cs>(), ...);
    }

}