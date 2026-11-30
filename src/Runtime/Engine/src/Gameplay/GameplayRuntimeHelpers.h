#pragma once
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace Engivix::GameplayHelpers {

    struct OverlapHitInfo {
        uint32_t EntityID = 0;
        std::string Tag;
        glm::vec3 Position{ 0.0f };
        float Distance = 0.0f;
    };

    std::string ResolveProjectPath(const std::string& rawPath);

    void EnsureEntityMaterialInstance(MeshRendererComponent& mr);
    void SyncEntityMaterialCache(MeshRendererComponent& mr);
    bool ApplyMaterialToEntity(Scene* scene, entt::entity handle, const std::string& pathOrName);
    void SetEntityMaterialColor(Scene* scene, entt::entity handle, const std::string& paramName, const glm::vec4& color);
    void SetEntityMaterialScalar(Scene* scene, entt::entity handle, const std::string& paramName, float value);
    float GetEntityMaterialScalar(Scene* scene, entt::entity handle, const std::string& paramName, float defaultVal = 0.0f);
    void SetEntityHitFlash(Scene* scene, entt::entity handle, float amount, const glm::vec3* colorOverride = nullptr);
    void TriggerEntityHitFlash(Scene* scene, entt::entity handle, float duration, float intensity, const glm::vec3* colorOverride = nullptr);

    entt::entity SpawnParticleBurstInScene(
        Scene* scene,
        const std::string& preset,
        const glm::vec3& pos,
        const glm::vec3* colorOverride = nullptr,
        int countOverride = -1,
        float durationOverride = -1.0f
    );

    entt::entity FindMainCameraEntity(Scene* scene);
    bool IsEntityGrounded(Scene* scene, entt::entity handle);
    std::vector<OverlapHitInfo> OverlapSphereEntities(Scene* scene, const glm::vec3& center, float radius);
    bool QueueSceneLevelLoad(const std::string& rawPath);

} // namespace Engivix::GameplayHelpers
