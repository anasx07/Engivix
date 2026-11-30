#include "Engivix/Scene/PrefabManager.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Scene/ComponentSerializer.h"
#include "Engivix/Core/Archive.h"
#include "Engivix/Core/Log.h"
#include <fstream>
#include <filesystem>

namespace Engivix {

    bool PrefabManager::CreatePrefabFromEntity(Entity entity, const std::string& filepath) {
        if (!entity || !entity.GetScene()) {
            ENG_CORE_ERROR("PrefabManager: Cannot create prefab from invalid entity!");
            return false;
        }

        // 1. Serialize entity and its hierarchy to .exprefab file
        PrefabSerializer::Serialize(entity, filepath);

        // 2. Attach PrefabComponent to the entity to mark it as the prototype instance
        if (!entity.HasComponent<PrefabComponent>()) {
            entity.AddComponent<PrefabComponent>();
        }
        auto& pc = entity.GetComponent<PrefabComponent>();
        pc.PrefabPath = filepath;
        if (entity.HasComponent<TagComponent>()) {
            pc.PrefabName = entity.GetComponent<TagComponent>().Tag;
        } else {
            pc.PrefabName = std::filesystem::path(filepath).stem().string();
        }
        pc.IsSynchronized = true;
        pc.PrefabVersion = 1;

        ENG_CORE_INFO("PrefabManager: Created prefab '{}' from entity '{}'", filepath, pc.PrefabName);
        return true;
    }

    Entity PrefabManager::InstantiatePrefab(
        Scene* scene,
        const std::string& filepath,
        const glm::vec3& position,
        const glm::vec3& rotation,
        const glm::vec3& scale
    ) {
        if (!scene) {
            ENG_CORE_ERROR("PrefabManager: Cannot instantiate prefab into null scene!");
            return {};
        }

        // 1. Create root entity in scene
        Entity root = scene->CreateEntity();
        if (!root) {
            ENG_CORE_ERROR("PrefabManager: Failed to create root entity for prefab '{}'", filepath);
            return {};
        }

        // 2. Attach PrefabComponent
        auto& pc = root.AddComponent<PrefabComponent>();
        pc.PrefabPath = filepath;
        pc.PrefabName = std::filesystem::path(filepath).stem().string();
        pc.IsSynchronized = false;
        pc.PrefabVersion = 1;

        // 3. Set desired initial placement transform
        if (root.HasComponent<TransformComponent>()) {
            auto& tc = root.GetComponent<TransformComponent>();
            tc.Translation = position;
            if (glm::length(rotation) > 0.0001f) {
                tc.SetRotation(rotation);
            }
            if (scale != glm::vec3(1.0f)) {
                tc.Scale = scale;
            }
        }

        // 4. Synchronize all components and spawn children from the prefab template
        if (!SyncPrefabInstance(root)) {
            ENG_CORE_ERROR("PrefabManager: Failed to sync prefab instance from '{}'", filepath);
            scene->DestroyEntity(root);
            return {};
        }

        ENG_CORE_INFO("PrefabManager: Instantiated prefab '{}' at [{}, {}, {}]", pc.PrefabName, position.x, position.y, position.z);
        return root;
    }

    bool PrefabManager::SyncPrefabInstance(Entity instance) {
        if (!instance || !instance.HasComponent<PrefabComponent>()) return false;

        auto& pc = instance.GetComponent<PrefabComponent>();
        if (pc.PrefabPath.empty()) return false;

        auto ar = Archive::OpenRead(pc.PrefabPath);
        if (!ar || !ar->IsValid()) {
            ENG_CORE_WARN("PrefabManager: Could not open prefab file '{}' for synchronization", pc.PrefabPath);
            return false;
        }

        const auto& rootJson = ar->Raw();
        if (!rootJson.contains("entities") || !rootJson["entities"].is_array() || rootJson["entities"].empty()) {
            return false;
        }

        const auto& templateJson = rootJson["entities"][0];
        Scene* scene = instance.GetScene();
        if (!scene) return false;

        // 1. Preserve instance-unique identity and local transform overrides
        UUID savedID = instance.HasComponent<IDComponent>() ? instance.GetComponent<IDComponent>().ID : UUID();
        TransformComponent savedTransform = instance.GetComponent<TransformComponent>();
        std::string savedTag = instance.HasComponent<TagComponent>() ? instance.GetComponent<TagComponent>().Tag : "";
        PrefabComponent savedPrefabComp = pc;

        // 2. Deserialize template components onto this instance
        ComponentSerializer::DeserializeEntity(instance, templateJson);

        // 3. Restore identity and overrides
        if (instance.HasComponent<IDComponent>()) {
            instance.GetComponent<IDComponent>().ID = savedID;
        }
        if (!pc.OverriddenComponents.count("TransformComponent")) {
            instance.GetComponent<TransformComponent>() = savedTransform;
        }
        if (!pc.OverriddenComponents.count("TagComponent") && !savedTag.empty()) {
            instance.GetComponent<TagComponent>().Tag = savedTag;
        }

        // 4. Handle children synchronization
        for (auto childHandle : pc.InstanceChildren) {
            if (scene->GetRegistry().valid(childHandle)) {
                scene->DestroyEntity({ childHandle, scene });
            }
        }
        savedPrefabComp.InstanceChildren.clear();

        // Recreate child entities if the prefab has child hierarchy (entities > 1)
        if (rootJson["entities"].size() > 1) {
            std::vector<Entity> createdChildren;
            createdChildren.push_back(instance); // index 0 is root

            for (size_t i = 1; i < rootJson["entities"].size(); i++) {
                const auto& childJson = rootJson["entities"][i];
                Entity child = scene->CreateEntity();
                ComponentSerializer::DeserializeEntity(child, childJson);

                // Ensure unique UUID for the child
                UUID newChildUUID;
                if (child.HasComponent<IDComponent>()) {
                    scene->RegisterEntityUUID(newChildUUID, child.GetHandle());
                    child.GetComponent<IDComponent>().ID = newChildUUID;
                } else {
                    child.AddComponent<IDComponent>(newChildUUID);
                    scene->RegisterEntityUUID(newChildUUID, child.GetHandle());
                }

                child.AddComponent<PrefabChildComponent>(instance.GetHandle(), static_cast<uint32_t>(i));
                createdChildren.push_back(child);
                savedPrefabComp.InstanceChildren.push_back(child.GetHandle());
            }

            for (size_t i = 1; i < createdChildren.size(); i++) {
                const auto& childJson = rootJson["entities"][i];
                if (childJson.contains("ParentIndex") && childJson["ParentIndex"].is_number_integer()) {
                    int parentIdx = childJson["ParentIndex"].get<int>();
                    if (parentIdx >= 0 && parentIdx < (int)createdChildren.size() && parentIdx != (int)i) {
                        scene->ParentEntity(createdChildren[i], createdChildren[parentIdx]);
                    }
                } else {
                    scene->ParentEntity(createdChildren[i], instance);
                }
            }
        }

        instance.GetComponent<PrefabComponent>() = savedPrefabComp;
        instance.GetComponent<PrefabComponent>().IsSynchronized = true;

        return true;
    }

    uint32_t PrefabManager::PropagatePrefabChanges(Scene* scene, const std::string& filepath) {
        if (!scene) return 0;

        uint32_t updatedCount = 0;
        auto view = scene->GetRegistry().view<PrefabComponent>();
        for (auto entityID : view) {
            auto& pc = view.get<PrefabComponent>(entityID);
            if (pc.PrefabPath == filepath) {
                Entity entity{ entityID, scene };
                if (SyncPrefabInstance(entity)) {
                    updatedCount++;
                }
            }
        }

        ENG_CORE_INFO("PrefabManager: Propagated changes from '{}' to {} instances in scene", filepath, updatedCount);
        return updatedCount;
    }

    uint32_t PrefabManager::SyncAllInScene(Scene* scene) {
        if (!scene) return 0;

        uint32_t count = 0;
        auto view = scene->GetRegistry().view<PrefabComponent>();
        for (auto entityID : view) {
            Entity entity{ entityID, scene };
            if (SyncPrefabInstance(entity)) {
                count++;
            }
        }
        return count;
    }

    bool PrefabManager::RevertToPrefab(Entity instance) {
        if (!instance || !instance.HasComponent<PrefabComponent>()) return false;
        instance.GetComponent<PrefabComponent>().OverriddenComponents.clear();
        return SyncPrefabInstance(instance);
    }

    bool PrefabManager::ApplyInstanceToPrefab(Entity instance) {
        if (!instance || !instance.HasComponent<PrefabComponent>()) return false;
        auto& pc = instance.GetComponent<PrefabComponent>();
        if (pc.PrefabPath.empty()) return false;

        // Save current instance back to the prefab asset file
        PrefabSerializer::Serialize(instance, pc.PrefabPath);
        pc.PrefabVersion++;

        // Propagate updated asset definitions to all other instances in the scene
        PropagatePrefabChanges(instance.GetScene(), pc.PrefabPath);
        return true;
    }

}
