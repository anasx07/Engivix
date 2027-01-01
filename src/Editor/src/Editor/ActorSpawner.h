#pragma once

#include "Editor/Panels/DetailsPanel/ParticleVFXPresets.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>
#include <memory>
#include <string>

namespace Engivix {

    struct ActorSpawnOptions {
        bool AlignToSurface = false;
        glm::vec3 SurfaceNormal = { 0.0f, 1.0f, 0.0f };
        bool ApplyDropOffsets = false; // Subtle height lift when dropping onto a floor surface in 3D
    };

    /**
     * Single source of truth for spawning Place Actors items from panels, drag-and-drop,
     * and viewport context menus so click == drag-drop == context-menu always stay in sync.
     */
    class ActorSpawner {
    public:
        static glm::quat ComputeAlignment(const glm::vec3& normal) {
            const glm::vec3 up(0.0f, 1.0f, 0.0f);
            const float nLen = glm::length(normal);
            if (nLen < 1e-4f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            const glm::vec3 n = normal / nLen;
            const float d = glm::dot(up, n);
            if (d > 0.9999f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            if (d < -0.9999f) return glm::angleAxis(glm::pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
            return glm::rotation(up, n);
        }

        static entt::entity SpawnAt(
            const std::shared_ptr<Scene>& scene,
            const std::string& actorId,
            const glm::vec3& spawnPos,
            const ActorSpawnOptions& opts = {}
        ) {
            if (!scene) return entt::null;

            // --- Basic ---
            if (actorId == "EmptyActor" || actorId == "EmptyEntity") {
                auto entity = scene->CreateEntity("Empty Actor");
                entity.GetComponent<TransformComponent>().Translation = spawnPos;
                return entity.GetHandle();
            }
            if (actorId == "PlayerStart") {
                auto entity = scene->CreateEntity("PlayerStart");
                entity.GetComponent<TransformComponent>().Translation = spawnPos;
                entity.AddComponent<PlayerStartComponent>();
                return entity.GetHandle();
            }
            if (actorId == "Camera") {
                auto entity = scene->CreateEntity("Camera");
                entity.GetComponent<TransformComponent>().Translation = spawnPos + (opts.ApplyDropOffsets ? glm::vec3(0.0f, 1.5f, 0.0f) : glm::vec3(0.0f));
                entity.AddComponent<CameraComponent>();
                return entity.GetHandle();
            }

            // --- Gameplay Rigs ---
            if (actorId == "ThirdPersonCharacter") {
                CharacterSetupSettings s;
                s.SpawnPosition = spawnPos;
                return GameplayPhysicsAutomations::SetupThirdPersonCharacter(scene, s).GetHandle();
            }
            if (actorId == "FirstPersonRig") {
                FirstPersonSetupSettings s;
                s.SpawnPosition = spawnPos;
                return GameplayPhysicsAutomations::SetupFirstPersonRig(scene, s).GetHandle();
            }
            if (actorId == "VehicleRig") {
                VehicleSetupSettings s;
                s.SpawnPosition = spawnPos;
                return GameplayPhysicsAutomations::SetupVehicleRig(scene, s).GetHandle();
            }

            // --- Lights ---
            if (actorId == "DirectionalLight") {
                auto entity = scene->CreateEntity("Directional Light");
                auto& t = entity.GetComponent<TransformComponent>();
                t.Translation = spawnPos + glm::vec3(0.0f, 5.0f, 0.0f);
                t.Rotation = { glm::radians(-45.0f), glm::radians(45.0f), 0.0f };
                entity.AddComponent<DirectionalLightComponent>();
                return entity.GetHandle();
            }
            if (actorId == "PointLight") {
                auto entity = scene->CreateEntity("Point Light");
                entity.GetComponent<TransformComponent>().Translation = spawnPos + (opts.ApplyDropOffsets ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f));
                entity.AddComponent<PointLightComponent>();
                return entity.GetHandle();
            }

            // --- Visuals & Volumes ---
            if (actorId == "PostProcessVolume") {
                auto entity = scene->CreateEntity("PostProcess Volume");
                entity.GetComponent<TransformComponent>().Translation = spawnPos;
                auto& pp = entity.AddComponent<PostProcessVolumeComponent>();
                pp.Unbound = true;
                return entity.GetHandle();
            }
            if (actorId == "SkyAtmosphere" || actorId == "SkySphere") {
                auto entity = scene->CreateEntity("Sky Atmosphere");
                entity.GetComponent<TransformComponent>().Translation = spawnPos;
                entity.AddComponent<SkySphereComponent>();
                return entity.GetHandle();
            }
            if (actorId == "ReflectionProbe") {
                auto entity = scene->CreateEntity("Reflection Probe");
                entity.GetComponent<TransformComponent>().Translation = spawnPos + (opts.ApplyDropOffsets ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f));
                entity.AddComponent<ReflectionProbeComponent>();
                return entity.GetHandle();
            }
            if (actorId == "WaterPlane") {
                auto entity = scene->CreateEntity("Water Surface");
                entity.GetComponent<TransformComponent>().Translation = spawnPos;
                entity.AddComponent<PlanarReflectionComponent>();
                return entity.GetHandle();
            }
            if (actorId == "VATCrowd") {
                auto entity = scene->CreateEntity("Stadium Crowd (VAT)");
                entity.GetComponent<TransformComponent>().Translation = spawnPos;
                entity.AddComponent<VATCrowdComponent>();
                return entity.GetHandle();
            }

            // --- VFX & Particles ---
            if (const auto* vfxPreset = FindParticleVFXPresetById(actorId)) {
                auto entity = scene->CreateEntity(vfxPreset->Label);
                auto& t = entity.GetComponent<TransformComponent>();
                t.Translation = opts.ApplyDropOffsets ? (spawnPos + opts.SurfaceNormal * 0.45f) : spawnPos;
                auto& pec = entity.AddComponent<ParticleEmitterComponent>();
                ApplyParticleVFXPreset(pec, *vfxPreset);
                if (vfxPreset->AddPointLight) {
                    auto& pl = entity.AddComponent<PointLightComponent>();
                    pl.Color = vfxPreset->LightColor;
                    pl.Intensity = vfxPreset->LightIntensity;
                    pl.Radius = vfxPreset->LightRadius;
                    pl.CastShadows = true;
                }
                return entity.GetHandle();
            }

            // --- Audio ---
            if (actorId == "AudioSource") {
                auto entity = scene->CreateEntity("Audio Source");
                entity.GetComponent<TransformComponent>().Translation = spawnPos + (opts.ApplyDropOffsets ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f));
                entity.AddComponent<AudioSourceComponent>();
                return entity.GetHandle();
            }

            // --- Shapes & Primitives ---
            Ref<Mesh> primMesh = nullptr;
            glm::vec3 defaultScale(1.0f);
            float bottomOffset = 0.5f;

            if (actorId == "Cube") {
                primMesh = Renderer3D::GetCubeMesh();
            } else if (actorId == "Sphere") {
                primMesh = Renderer3D::GetSphereMesh();
            } else if (actorId == "Cylinder") {
                primMesh = Renderer3D::GetCylinderMesh();
                if (opts.ApplyDropOffsets) { defaultScale = { 1.0f, 1.5f, 1.0f }; bottomOffset = 0.75f; }
            } else if (actorId == "Capsule") {
                primMesh = Renderer3D::GetCylinderMesh();
            } else if (actorId == "Cone") {
                primMesh = Renderer3D::GetConeMesh();
            } else if (actorId == "Torus") {
                primMesh = Renderer3D::GetTorusMesh();
                if (opts.ApplyDropOffsets) { defaultScale = { 1.2f, 1.2f, 1.2f }; bottomOffset = 0.6f; }
            } else if (actorId == "Plane") {
                primMesh = Renderer3D::GetCubeMesh();
                defaultScale = opts.ApplyDropOffsets ? glm::vec3(5.0f, 5.0f, 5.0f) : glm::vec3(5.0f, 0.05f, 5.0f);
                bottomOffset = 0.02f;
            } else {
                // Never silently spawn a fake placeholder cube for an unknown actor ID.
                ENG_CORE_WARN("[ActorSpawner] Unknown actorId '{}' — spawning Empty Actor instead of placeholder cube.", actorId);
                auto fallback = scene->CreateEntity(actorId);
                fallback.GetComponent<TransformComponent>().Translation = spawnPos;
                return fallback.GetHandle();
            }

            auto entity = scene->CreateEntity(actorId);
            auto& t = entity.GetComponent<TransformComponent>();
            if (opts.AlignToSurface) {
                t.Translation = spawnPos + opts.SurfaceNormal * bottomOffset;
                t.SetRotation(ComputeAlignment(opts.SurfaceNormal));
            } else {
                t.Translation = spawnPos;
            }
            t.Scale = defaultScale;

            auto& mrc = entity.AddComponent<MeshRendererComponent>();
            mrc.MeshData = AssetManager::ImportAsset("EngineContent/models/" + actorId + ".glb");
            mrc.Material = AssetManager::ImportAsset("EngineContent/materials/Default.exmat");
            if (primMesh) {
                mrc.MeshCached = primMesh;
                mrc.CachedMeshHandle = mrc.MeshData;
                mrc.MeshCachedLoaded = true;
                if (mrc.MeshData != 0) {
                    AssetManager::AddAssetToCache(mrc.MeshData, primMesh);
                }
            }
            return entity.GetHandle();
        }
    };

}
