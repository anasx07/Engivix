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
        CameraComponent, SpriteRendererComponent, MeshRendererComponent, InstancedStaticMeshComponent,
        DirectionalLightComponent, PointLightComponent, SpotLightComponent,
        NativeScriptComponent, Rigidbody2DComponent, BoxCollider2DComponent,
        RigidbodyComponent, BoxColliderComponent, SphereColliderComponent, CapsuleColliderComponent, MeshColliderComponent, CharacterControllerComponent, CharacterMovementComponent,
        SkySphereComponent, PostProcessVolumeComponent, PlanarReflectionComponent, UIComponent, BlueprintComponent, BlueprintChildComponent, PrefabComponent, PrefabChildComponent, ReflectionProbeComponent,
        GameplayTagComponent, AttributeSetComponent, AbilitySystemComponent, NodePathCacheComponent, SignalConnectionComponent,
        BlackboardComponent, BehaviorTreeComponent, AudioSourceComponent, AudioListenerComponent, AudioReverbZoneComponent, VehicleAudioComponent,
        WorldStreamingVolumeComponent, HLODProxyComponent,
        CameraSpringArmComponent, VehicleComponent, VehicleAIControllerComponent, RoadSplineComponent, PlayerStartComponent, PhysicsImpactSoundComponent, PhysicalMaterialComponent, NavMeshBoundsComponent, FloatingHealthBarComponent, ParticleEmitterComponent, RibbonTrailComponent,
        SkeletalMeshComponent, AnimatorComponent, SocketAttachmentComponent, FootIKComponent,
        HurtboxComponent, MeleeWeaponTracerComponent, CombatComponent,
        VelocityComponent, CrowdAgentComponent, VATCrowdComponent
    >;

    template<typename Func, typename... Cs>
    void ForEachComponent(ComponentList<Cs...>, Func&& func) {
        (func.template operator()<Cs>(), ...);
    }

}