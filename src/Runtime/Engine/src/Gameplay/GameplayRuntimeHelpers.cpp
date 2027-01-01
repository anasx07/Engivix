#include "Gameplay/GameplayRuntimeHelpers.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/MessageQueue.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/Renderer3D.h"
#include <algorithm>
#include <cctype>
#include <filesystem>

namespace Engivix::GameplayHelpers {

    std::string ResolveProjectPath(const std::string& rawPath) {
        if (rawPath.empty()) return "";
        std::string norm = rawPath;
        std::replace(norm.begin(), norm.end(), '\\', '/');

        auto tryCandidate = [](const std::filesystem::path& p) -> std::string {
            std::error_code ec;
            if (!p.empty() && std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec)) {
                return p.lexically_normal().generic_string();
            }
            return "";
        };

        if (auto direct = tryCandidate(norm); !direct.empty()) {
            return direct;
        }

        const std::string projectRoot = VFS::GetActiveProjectRoot();
        if (!projectRoot.empty()) {
            std::filesystem::path root(projectRoot);
            for (const auto& candidate : {
                root / norm,
                root / "Scripts" / norm,
                root / "src" / norm,
                root / "Content" / "Scripts" / norm,
                root / "Content" / norm
            }) {
                if (auto hit = tryCandidate(candidate); !hit.empty()) {
                    return hit;
                }
            }
        }

        std::string vfsResolved = VFS::Resolve(norm);
        if (!vfsResolved.empty() && vfsResolved != norm) {
            if (auto hit = tryCandidate(vfsResolved); !hit.empty()) {
                return hit;
            }
        }

        for (const std::string& vfsCand : {
            norm,
            std::string("Scripts/") + norm,
            std::string("Content/Scripts/") + norm,
            std::string("Content/") + norm
        }) {
            if (VFS::Exists(vfsCand)) {
                return vfsCand;
            }
        }

        return norm;
    }

    void EnsureEntityMaterialInstance(MeshRendererComponent& mr) {
        AssetHandle currentHandle = mr.GetMaterial(0);
        if (currentHandle == 0 && mr.MaterialCachedLoaded && mr.MaterialCached) {
            return;
        }
        Ref<MaterialAsset> src = mr.MaterialCached;
        if (!src && currentHandle != 0) {
            src = AssetManager::GetMaterial(currentHandle);
        }
        if (src) {
            mr.MaterialCached = CreateRef<MaterialAsset>(*src);
        } else {
            mr.MaterialCached = CreateRef<MaterialAsset>();
        }
        mr.Material = 0;
        mr.Materials.clear();
        mr.CachedMaterialHandle = 0;
        mr.MaterialCachedLoaded = true;
    }

    void SyncEntityMaterialCache(MeshRendererComponent& mr) {
        if (!mr.MaterialCached) return;
        mr.RuntimeMaterialCached = ToRuntimeMaterial(*mr.MaterialCached);
        mr.CachedMaterialRevision = mr.MaterialCached->GetEffectiveRevision();
    }

    bool ApplyMaterialToEntity(Scene* scene, entt::entity handle, const std::string& pathOrName) {
        if (!scene || !scene->GetRegistry().valid(handle) || pathOrName.empty()) return false;

        Ref<MaterialAsset> mat = AssetManager::FindMaterialByName(pathOrName);
        AssetHandle matHandle = mat ? mat->Handle : AssetHandle(0);
        if (matHandle == 0) {
            matHandle = AssetManager::ImportAsset(pathOrName);
            if (matHandle != 0) {
                mat = AssetManager::GetMaterial(matHandle);
            }
        }
        if (!mat || matHandle == 0) return false;
        if (!scene->GetRegistry().all_of<MeshRendererComponent>(handle)) {
            if (scene->GetRegistry().all_of<SkeletalMeshComponent>(handle)) {
                auto& sm = scene->GetRegistry().get<SkeletalMeshComponent>(handle);
                sm.SetMaterial(0, matHandle, pathOrName);
                return true;
            }
            return false;
        }
        auto& mr = scene->GetRegistry().get<MeshRendererComponent>(handle);
        mr.SetMaterial(0, matHandle);
        mr.MaterialCached = mat;
        mr.RuntimeMaterialCached = ToRuntimeMaterial(*mat);
        mr.CachedMaterialHandle = matHandle;
        mr.CachedMaterialRevision = mat->GetEffectiveRevision();
        mr.MaterialCachedLoaded = true;
        mr.HitFlashTimer = 0.0f;
        mr.HitFlashDuration = 0.0f;
        return true;
    }

    void SetEntityMaterialColor(Scene* scene, entt::entity handle, const std::string& paramName, const glm::vec4& color) {
        if (!scene || !scene->GetRegistry().valid(handle) || paramName.empty() ||
            !scene->GetRegistry().all_of<MeshRendererComponent>(handle)) return;
        auto& mr = scene->GetRegistry().get<MeshRendererComponent>(handle);
        EnsureEntityMaterialInstance(mr);
        if (!mr.MaterialCached) return;
        mr.MaterialCached->SetColor(paramName, color);
        SyncEntityMaterialCache(mr);
    }

    void SetEntityMaterialScalar(Scene* scene, entt::entity handle, const std::string& paramName, float value) {
        if (!scene || !scene->GetRegistry().valid(handle) || paramName.empty() ||
            !scene->GetRegistry().all_of<MeshRendererComponent>(handle)) return;
        auto& mr = scene->GetRegistry().get<MeshRendererComponent>(handle);
        EnsureEntityMaterialInstance(mr);
        if (!mr.MaterialCached) return;
        mr.MaterialCached->SetScalar(paramName, value);
        if (paramName == "HitFlashAmount" || paramName == "HitFlash" || paramName == "HitFlashIntensity") {
            mr.HitFlashTimer = 0.0f;
            mr.HitFlashDuration = 0.0f;
        }
        SyncEntityMaterialCache(mr);
    }

    float GetEntityMaterialScalar(Scene* scene, entt::entity handle, const std::string& paramName, float defaultVal) {
        if (!scene || !scene->GetRegistry().valid(handle) || paramName.empty() ||
            !scene->GetRegistry().all_of<MeshRendererComponent>(handle)) {
            return defaultVal;
        }
        const auto& mr = scene->GetRegistry().get<MeshRendererComponent>(handle);
        Ref<MaterialAsset> mat = mr.MaterialCached;
        if (!mat && mr.GetMaterial(0) != 0) {
            mat = AssetManager::GetMaterial(mr.GetMaterial(0));
        }
        return mat ? mat->GetScalar(paramName, defaultVal) : defaultVal;
    }

    void SetEntityHitFlash(Scene* scene, entt::entity handle, float amount, const glm::vec3* colorOverride) {
        if (!scene || !scene->GetRegistry().valid(handle)) return;
        if (scene->GetRegistry().all_of<SkeletalMeshComponent>(handle) &&
            !scene->GetRegistry().all_of<MeshRendererComponent>(handle)) {
            auto& sm = scene->GetRegistry().get<SkeletalMeshComponent>(handle);
            sm.HitFlashTimer = 0.0f;
            sm.HitFlashDuration = 0.0f;
            sm.HitFlashPeakAmount = std::max(0.0f, amount);
            if (colorOverride) {
                sm.HitFlashColor = *colorOverride;
            } else {
                sm.HitFlashColor = glm::vec3(1.0f, 1.0f, 1.0f);
            }
            return;
        }
        if (!scene->GetRegistry().all_of<MeshRendererComponent>(handle)) return;
        auto& mr = scene->GetRegistry().get<MeshRendererComponent>(handle);
        EnsureEntityMaterialInstance(mr);
        if (!mr.MaterialCached) return;
        mr.HitFlashTimer = 0.0f;
        mr.HitFlashDuration = 0.0f;
        mr.HitFlashPeakAmount = std::max(0.0f, amount);
        mr.MaterialCached->SetScalar("HitFlashAmount", mr.HitFlashPeakAmount);
        if (colorOverride) {
            mr.MaterialCached->SetVector3("HitFlashColor", *colorOverride);
        } else if (!mr.MaterialCached->HasParameter("HitFlashColor")) {
            mr.MaterialCached->SetVector3("HitFlashColor", glm::vec3(1.0f, 1.0f, 1.0f));
        }
        SyncEntityMaterialCache(mr);
    }

    void TriggerEntityHitFlash(Scene* scene, entt::entity handle, float duration, float intensity, const glm::vec3* colorOverride) {
        if (!scene || !scene->GetRegistry().valid(handle)) return;
        if (scene->GetRegistry().all_of<SkeletalMeshComponent>(handle) &&
            !scene->GetRegistry().all_of<MeshRendererComponent>(handle)) {
            auto& sm = scene->GetRegistry().get<SkeletalMeshComponent>(handle);
            sm.HitFlashDuration = std::max(0.001f, duration);
            sm.HitFlashTimer = sm.HitFlashDuration;
            sm.HitFlashPeakAmount = std::max(0.0f, intensity);
            if (colorOverride) {
                sm.HitFlashColor = *colorOverride;
            } else {
                sm.HitFlashColor = glm::vec3(1.0f, 1.0f, 1.0f);
            }
            return;
        }
        if (!scene->GetRegistry().all_of<MeshRendererComponent>(handle)) return;
        auto& mr = scene->GetRegistry().get<MeshRendererComponent>(handle);
        EnsureEntityMaterialInstance(mr);
        if (!mr.MaterialCached) return;
        mr.HitFlashDuration = std::max(0.001f, duration);
        mr.HitFlashTimer = mr.HitFlashDuration;
        mr.HitFlashPeakAmount = std::max(0.0f, intensity);
        mr.MaterialCached->SetScalar("HitFlashAmount", mr.HitFlashPeakAmount);
        if (colorOverride) {
            mr.MaterialCached->SetVector3("HitFlashColor", *colorOverride);
        } else if (!mr.MaterialCached->HasParameter("HitFlashColor")) {
            mr.MaterialCached->SetVector3("HitFlashColor", glm::vec3(1.0f, 1.0f, 1.0f));
        }
        SyncEntityMaterialCache(mr);
    }

    entt::entity SpawnParticleBurstInScene(
        Scene* scene,
        const std::string& preset,
        const glm::vec3& pos,
        const glm::vec3* colorOverride,
        int countOverride,
        float durationOverride
    ) {
        if (!scene) return entt::null;
        std::string cleanPreset = preset.empty() ? "Sparks" : preset;
        std::string lower = cleanPreset;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        ParticleEmitterComponent spec;
        float duration = 0.65f;

        if (lower == "portal") {
            spec.Type = GPUParticleType::Sparks;
            spec.MaxParticles = 140;
            spec.InitialSpeed = 10.5f;
            spec.Spread = 0.95f;
            spec.Size = 0.18f;
            spec.Gravity = { 0.0f, -2.5f, 0.0f };
            spec.ColorStart = { 0.2f, 0.92f, 1.0f, 1.0f };
            spec.ColorEnd = { 0.72f, 0.25f, 1.0f, 0.0f };
            duration = 0.7f;
        } else if (lower == "coin") {
            spec.Type = GPUParticleType::Sparks;
            spec.MaxParticles = 90;
            spec.InitialSpeed = 7.5f;
            spec.Spread = 0.9f;
            spec.Size = 0.14f;
            spec.Gravity = { 0.0f, -6.0f, 0.0f };
            spec.ColorStart = { 1.0f, 0.88f, 0.25f, 1.0f };
            spec.ColorEnd = { 1.0f, 0.5f, 0.05f, 0.0f };
            duration = 0.55f;
        } else if (lower == "boost") {
            spec.Type = GPUParticleType::Sparks;
            spec.MaxParticles = 120;
            spec.InitialSpeed = 11.5f;
            spec.Spread = 0.7f;
            spec.Size = 0.16f;
            spec.Gravity = { 0.0f, -3.5f, 0.0f };
            spec.ColorStart = { 0.15f, 0.96f, 1.0f, 1.0f };
            spec.ColorEnd = { 0.1f, 0.45f, 1.0f, 0.0f };
            duration = 0.5f;
        } else if (lower == "goal") {
            spec.Type = GPUParticleType::Sparks;
            spec.MaxParticles = 240;
            spec.InitialSpeed = 14.0f;
            spec.Spread = 0.85f;
            spec.Size = 0.2f;
            spec.Gravity = { 0.0f, -8.5f, 0.0f };
            spec.ColorStart = { 0.2f, 1.0f, 0.45f, 1.0f };
            spec.ColorEnd = { 1.0f, 0.85f, 0.2f, 0.0f };
            duration = 1.25f;
        } else {
            if (lower == "smoke") spec.Type = GPUParticleType::Smoke;
            else if (lower == "fire") spec.Type = GPUParticleType::Fire;
            else if (lower == "rain") spec.Type = GPUParticleType::Rain;
            else if (lower == "custom") spec.Type = GPUParticleType::Custom;
            else spec.Type = GPUParticleType::Sparks;
            spec.MaxParticles = 120;
            spec.InitialSpeed = 9.0f;
            spec.Spread = 0.85f;
            spec.Size = 0.16f;
            if (spec.Type == GPUParticleType::Smoke) {
                spec.ColorStart = { 0.78f, 0.82f, 0.88f, 0.85f };
                spec.ColorEnd = { 0.45f, 0.48f, 0.55f, 0.0f };
            }
        }

        if (colorOverride) {
            spec.ColorStart = { colorOverride->r, colorOverride->g, colorOverride->b, 1.0f };
            spec.ColorEnd = { colorOverride->r * 0.5f, colorOverride->g * 0.5f, colorOverride->b * 0.8f, 0.0f };
        }
        if (countOverride > 0) {
            spec.MaxParticles = static_cast<uint32_t>(std::clamp(countOverride, 8, 5000));
        }
        if (durationOverride > 0.0f) {
            duration = std::clamp(durationOverride, 0.1f, 10.0f);
        }

        spec.Lifetime = std::max(0.25f, duration * 0.9f);
        spec.SpawnRate = std::max(120.0f, static_cast<float>(spec.MaxParticles) / std::max(0.2f, spec.Lifetime * 0.5f));

        Entity ent = scene->CreateEntity("ParticleBurst_" + cleanPreset);
        auto& tc = ent.GetComponent<TransformComponent>();
        tc.Translation = pos;
        auto& pec = ent.AddComponent<ParticleEmitterComponent>(spec);
        pec.Active = true;
        if (duration > 0.0f) {
            auto& vfx = ent.AddComponent<TransientVFXComponent>();
            vfx.TimeRemaining = duration;
        }
        scene->MarkTransformDirty(ent.GetHandle());
        return ent.GetHandle();
    }

    entt::entity FindMainCameraEntity(Scene* scene) {
        if (!scene) return entt::null;
        auto view = scene->GetRegistry().view<TransformComponent, CameraComponent>();
        entt::entity fallback = entt::null;
        for (auto e : view) {
            const auto& cam = view.get<CameraComponent>(e);
            if (cam.IsHUDCamera) continue;
            if (cam.Primary) return e;
            if (fallback == entt::null) fallback = e;
        }
        return fallback;
    }

    bool IsEntityGrounded(Scene* scene, entt::entity handle) {
        if (!scene) return false;
        PhysicsWorld* pw = scene->GetPhysicsWorld();
        if (!pw) return false;
        auto& reg = scene->GetRegistry();
        if (!reg.valid(handle)) return false;

        uint32_t entId = static_cast<uint32_t>(handle);
        if (reg.all_of<CharacterControllerComponent>(handle)) {
            return pw->IsCharacterOnGround(entId);
        }
        if (reg.all_of<TransformComponent>(handle)) {
            glm::vec3 origin = glm::vec3(scene->GetWorldTransform(handle)[3]);
            float probeDist = 0.75f;
            const glm::vec3 scale = reg.get<TransformComponent>(handle).Scale;
            if (reg.all_of<BoxColliderComponent>(handle)) {
                const glm::vec3 halfExt = reg.get<BoxColliderComponent>(handle).Size * glm::abs(scale);
                probeDist = glm::length(halfExt) + 0.12f;
            } else if (reg.all_of<SphereColliderComponent>(handle)) {
                const float maxScale = std::max({ std::abs(scale.x), std::abs(scale.y), std::abs(scale.z) });
                probeDist = reg.get<SphereColliderComponent>(handle).Radius * maxScale + 0.12f;
            } else if (reg.all_of<CapsuleColliderComponent>(handle)) {
                probeDist = (reg.get<CapsuleColliderComponent>(handle).Height * 0.5f) * std::abs(scale.y) + 0.12f;
            }
            return pw->RaycastIgnoring(origin, glm::vec3(0.0f, -1.0f, 0.0f), probeDist, entId).Hit;
        }
        return false;
    }

    std::vector<OverlapHitInfo> OverlapSphereEntities(Scene* scene, const glm::vec3& center, float radius) {
        std::vector<OverlapHitInfo> hits;
        if (!scene || radius <= 0.0f) return hits;

        auto view = scene->GetRegistry().view<TransformComponent, TagComponent>();
        for (auto e : view) {
            const auto& tc = view.get<TransformComponent>(e);
            float entityRadius = 0.0f;
            if (scene->GetRegistry().all_of<SphereColliderComponent>(e)) {
                entityRadius = std::max(entityRadius, scene->GetRegistry().get<SphereColliderComponent>(e).Radius);
            }
            if (scene->GetRegistry().all_of<BoxColliderComponent>(e)) {
                entityRadius = std::max(entityRadius, glm::length(scene->GetRegistry().get<BoxColliderComponent>(e).Size));
            }
            float dist = glm::distance(center, tc.Translation);
            if (dist <= (radius + entityRadius)) {
                hits.push_back({ static_cast<uint32_t>(e), view.get<TagComponent>(e).Tag, tc.Translation, dist });
            }
        }
        std::sort(hits.begin(), hits.end(), [](const OverlapHitInfo& a, const OverlapHitInfo& b) {
            return a.Distance < b.Distance;
        });
        return hits;
    }

    bool QueueSceneLevelLoad(const std::string& rawPath) {
        if (rawPath.empty() || !Service<SceneManager>::IsRegistered()) return false;
        std::string resolved = ResolveProjectPath(rawPath);
        MessageQueue::Get().Push([resolved]() {
            if (Service<SceneManager>::IsRegistered()) {
                Service<SceneManager>::Get().LoadScene(resolved);
            }
        });
        return true;
    }

} // namespace Engivix::GameplayHelpers
