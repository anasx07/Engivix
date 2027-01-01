#include "Engivix/Scene/PrefabManager.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Scene/ComponentSerializer.h"
#include "Engivix/Core/Archive.h"
#include "Engivix/Core/Log.h"
#include <fstream>
#include <filesystem>
#include <unordered_set>

namespace Engivix {

    namespace {
        void MergeOverridesIntoEntityJson(nlohmann::json& entityJson, const nlohmann::json& overrides) {
            if (!entityJson.is_object() || !overrides.is_object()) return;
            for (auto& [compName, fieldPatch] : overrides.items()) {
                if (!fieldPatch.is_object()) {
                    entityJson[compName] = fieldPatch;
                    continue;
                }
                if (!entityJson.contains(compName) || !entityJson[compName].is_object()) {
                    entityJson[compName] = fieldPatch;
                    continue;
                }
                for (auto& [fieldName, value] : fieldPatch.items()) {
                    entityJson[compName][fieldName] = value;
                }
            }
        }

        bool PrefabInheritsFrom(const std::string& prefabPath, const std::string& targetBasePath) {
            if (prefabPath.empty() || targetBasePath.empty()) return false;
            if (prefabPath == targetBasePath) return true;

            std::unordered_set<std::string> visited;
            std::string current = prefabPath;
            while (!current.empty() && visited.insert(current).second) {
                if (current == targetBasePath) return true;
                auto ar = Archive::OpenRead(current);
                if (!ar || !ar->IsValid()) break;
                const auto& j = ar->Raw();
                if (j.contains("parentPrefab") && j["parentPrefab"].is_string()) {
                    current = j["parentPrefab"].get<std::string>();
                } else {
                    break;
                }
            }
            return false;
        }
    }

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

    bool PrefabManager::CreatePrefabVariant(
        const std::string& basePrefabPath,
        const std::string& variantPath,
        const nlohmann::json& overrides
    ) {
        if (basePrefabPath.empty() || variantPath.empty()) {
            ENG_CORE_ERROR("PrefabManager: CreatePrefabVariant requires valid base and variant paths.");
            return false;
        }

        nlohmann::json variantDoc;
        variantDoc["parentPrefab"] = basePrefabPath;
        variantDoc["overrides"] = overrides.is_object() ? overrides : nlohmann::json::object();

        std::filesystem::path outPath(variantPath);
        if (outPath.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(outPath.parent_path(), ec);
        }

        std::ofstream out(variantPath, std::ios::out | std::ios::trunc);
        if (!out.is_open()) {
            ENG_CORE_ERROR("PrefabManager: Failed to write prefab variant '{}'", variantPath);
            return false;
        }
        out << variantDoc.dump(2);
        return out.good();
    }

    bool PrefabManager::ResolvePrefabChain(const std::string& prefabPath, nlohmann::json& outMergedJson) {
        if (prefabPath.empty()) return false;

        std::vector<nlohmann::json> chain;
        std::unordered_set<std::string> visited;
        std::string current = prefabPath;

        while (!current.empty()) {
            if (!visited.insert(current).second) {
                ENG_CORE_ERROR("PrefabManager: Cyclic prefab inheritance detected involving '{}'", current);
                return false;
            }

            auto ar = Archive::OpenRead(current);
            if (!ar || !ar->IsValid()) {
                ENG_CORE_WARN("PrefabManager: Could not open prefab file '{}' while resolving inheritance chain", current);
                return false;
            }

            const auto& doc = ar->Raw();
            chain.push_back(doc);

            if (doc.contains("parentPrefab") && doc["parentPrefab"].is_string()) {
                current = doc["parentPrefab"].get<std::string>();
            } else {
                break;
            }
        }

        if (chain.empty()) return false;

        // Start from the root base prefab (back of chain) and apply derived variant overrides forward.
        outMergedJson = chain.back();
        if (!outMergedJson.contains("entities") || !outMergedJson["entities"].is_array() || outMergedJson["entities"].empty()) {
            return false;
        }

        for (size_t idx = chain.size() - 1; idx-- > 0; ) {
            const auto& variantDoc = chain[idx];
            if (variantDoc.contains("overrides") && variantDoc["overrides"].is_object()) {
                MergeOverridesIntoEntityJson(outMergedJson["entities"][0], variantDoc["overrides"]);
            }
        }
        return true;
    }

    bool PrefabManager::SetPropertyOverride(
        Entity instance,
        const std::string& componentName,
        const std::string& fieldName,
        const nlohmann::json& value
    ) {
        if (!instance || !instance.HasComponent<PrefabComponent>() || componentName.empty() || fieldName.empty()) {
            return false;
        }
        auto& pc = instance.GetComponent<PrefabComponent>();
        nlohmann::json root = nlohmann::json::object();
        if (!pc.PropertyOverridesJson.empty()) {
            root = nlohmann::json::parse(pc.PropertyOverridesJson, nullptr, false);
            if (!root.is_object()) root = nlohmann::json::object();
        }
        root[componentName][fieldName] = value;
        pc.PropertyOverridesJson = root.dump();
        pc.OverriddenComponents.insert(componentName);
        return true;
    }

    bool PrefabManager::ClearPropertyOverride(
        Entity instance,
        const std::string& componentName,
        const std::string& fieldName
    ) {
        if (!instance || !instance.HasComponent<PrefabComponent>() || componentName.empty() || fieldName.empty()) {
            return false;
        }
        auto& pc = instance.GetComponent<PrefabComponent>();
        if (pc.PropertyOverridesJson.empty()) return true;

        nlohmann::json root = nlohmann::json::parse(pc.PropertyOverridesJson, nullptr, false);
        if (!root.is_object() || !root.contains(componentName) || !root[componentName].is_object()) {
            return true;
        }

        root[componentName].erase(fieldName);
        if (root[componentName].empty()) {
            root.erase(componentName);
            pc.OverriddenComponents.erase(componentName);
        }
        pc.PropertyOverridesJson = root.empty() ? std::string() : root.dump();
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

        // 4. Synchronize all components and spawn children from the resolved prefab chain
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

        nlohmann::json rootJson;
        if (!ResolvePrefabChain(pc.PrefabPath, rootJson)) {
            return false;
        }

        if (!rootJson.contains("entities") || !rootJson["entities"].is_array() || rootJson["entities"].empty()) {
            return false;
        }

        nlohmann::json templateJson = rootJson["entities"][0];
        Scene* scene = instance.GetScene();
        if (!scene) return false;

        // Apply per-instance sparse property overrides on top of the resolved prefab chain.
        if (!pc.PropertyOverridesJson.empty()) {
            const nlohmann::json instOverrides = nlohmann::json::parse(pc.PropertyOverridesJson, nullptr, false);
            if (instOverrides.is_object()) {
                MergeOverridesIntoEntityJson(templateJson, instOverrides);
            }
        }

        // 1. Preserve instance-unique identity and placement transform
        UUID savedID = instance.HasComponent<IDComponent>() ? instance.GetComponent<IDComponent>().ID : UUID();
        TransformComponent savedTransform = instance.GetComponent<TransformComponent>();
        std::string savedTag = instance.HasComponent<TagComponent>() ? instance.GetComponent<TagComponent>().Tag : "";
        PrefabComponent savedPrefabComp = pc;

        // 2. Deserialize merged template + overrides onto this instance
        ComponentSerializer::DeserializeEntity(instance, templateJson);

        // 3. Restore identity and instance placement transform/tag
        if (instance.HasComponent<IDComponent>()) {
            instance.GetComponent<IDComponent>().ID = savedID;
        }
        instance.GetComponent<TransformComponent>() = savedTransform;
        if (!savedTag.empty()) {
            instance.GetComponent<TagComponent>().Tag = savedTag;
        }

        // 4. Handle children synchronization
        for (auto childHandle : savedPrefabComp.InstanceChildren) {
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
            if (PrefabInheritsFrom(pc.PrefabPath, filepath)) {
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
        auto& pc = instance.GetComponent<PrefabComponent>();
        pc.OverriddenComponents.clear();
        pc.PropertyOverridesJson.clear();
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
