// DetailCustomizationRegistry.cpp - Force recompile
#include "DetailCustomizationRegistry.h"
#include "DetailCustomizations.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/GAS/GAS.h"
#include "DetailCustomizationIncludes.generated.h"



namespace Engivix {

    std::vector<DetailCustomizationEntry> DetailCustomizationRegistry::s_Entries;

    void DetailCustomizationRegistry::AddEntry(DetailCustomizationEntry entry) {
        if (entry.ComponentTypeHash != 0) {
            for (const auto& existing : s_Entries) {
                if (existing.ComponentTypeHash == entry.ComponentTypeHash) {
                    return;
                }
            }
        }
        s_Entries.push_back(std::move(entry));
    }

    const std::vector<DetailCustomizationEntry>& DetailCustomizationRegistry::GetEntries() {
        return s_Entries;
    }

    void DetailCustomizationRegistry::InitDefaultCustomizations() {
        if (!s_Entries.empty()) return; // Already initialized

        // Register default component customizations
        RegisterCustomization<TransformCustomization, TransformComponent>("Transform");
        RegisterCustomization<TagCustomization, TagComponent>("Tag");
        RegisterCustomization<MeshRendererCustomization, MeshRendererComponent>("Mesh Renderer");
        RegisterCustomization<SkeletalMeshCustomization, SkeletalMeshComponent>("Skeletal Mesh");
        RegisterCustomization<AnimatorCustomization, AnimatorComponent>("Animator");
        RegisterCustomization<SocketAttachmentCustomization, SocketAttachmentComponent>("Socket Attachment");
        RegisterCustomization<VATCrowdCustomization, VATCrowdComponent>("VAT Crowd");
        RegisterCustomization<RibbonTrailCustomization, RibbonTrailComponent>("Ribbon Trail");
        RegisterCustomization<VehicleAudioCustomization, VehicleAudioComponent>("Vehicle Audio");
        RegisterCustomization<ParticleEmitterCustomization, ParticleEmitterComponent>("Particle Emitter");
        RegisterCustomization<SpriteRendererCustomization, SpriteRendererComponent>("Sprite Renderer");
        RegisterCustomization<DirectionalLightCustomization, DirectionalLightComponent>("Directional Light");
        RegisterCustomization<PointLightCustomization, PointLightComponent>("Point Light");
        RegisterCustomization<CameraCustomization, CameraComponent>("Camera");
        RegisterCustomization<Rigidbody2DCustomization, Rigidbody2DComponent>("Rigidbody 2D");
        RegisterCustomization<CapsuleColliderCustomization, CapsuleColliderComponent>("Capsule Collider");
        RegisterCustomization<BoxColliderCustomization, BoxColliderComponent>("Box Collider");
        RegisterCustomization<SphereColliderCustomization, SphereColliderComponent>("Sphere Collider");
        RegisterCustomization<RigidbodyCustomization, RigidbodyComponent>("Rigidbody");
        RegisterCustomization<NativeScriptCustomization, NativeScriptComponent>("Native Script");
        RegisterCustomization<SkySphereCustomization, SkySphereComponent>("Sky Sphere");
        RegisterCustomization<PostProcessVolumeCustomization, PostProcessVolumeComponent>("Post Process Volume");
        RegisterCustomization<ReflectionProbeCustomization, ReflectionProbeComponent>("Reflection Probe");
        RegisterCustomization<UICustomization, UIComponent>("UI");
        RegisterCustomization<BlueprintCustomization, BlueprintComponent>("Blueprint");
        RegisterCustomization<AttributeSetCustomization, AttributeSetComponent>("Attribute Set");
        RegisterCustomization<AudioSourceCustomization, AudioSourceComponent>("Audio Source");
        RegisterCustomization<VehicleCustomization, VehicleComponent>("Vehicle");
        RegisterCustomization<VehicleAICustomization, VehicleAIControllerComponent>("Vehicle AI Controller");
        RegisterCustomization<PlayerStartCustomization, PlayerStartComponent>("Player Start");
        RegisterCustomization<RoadSplineCustomization, RoadSplineComponent>("Road Spline");
        RegisterCustomization<WorldStreamingCustomization, WorldStreamingVolumeComponent>("World Streaming Volume");

        #include "DetailCustomizationRegistry.generated.h"
    }

}
