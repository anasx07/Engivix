#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ComponentSerializer.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Archive.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <unordered_set>

namespace Engivix {

    using json = nlohmann::json;

    static void SerializeEntityRecursive(Entity entity, json& outArray, std::unordered_set<entt::entity>& visited, std::unordered_map<entt::entity, int>& handleToIndex) {
        if (!entity.IsValid()) return;
        if (visited.find(entity.GetHandle()) != visited.end()) {
            const std::string tagName = entity.HasComponent<TagComponent>() ? entity.GetComponent<TagComponent>().Tag : "<unnamed>";
            ENG_CORE_WARN("PrefabSerializer: Circular reference detected during serialization at entity '{}'! Breaking recursion.", tagName);
            return;
        }
        visited.insert(entity.GetHandle());

        const int index = static_cast<int>(outArray.size());
        handleToIndex[entity.GetHandle()] = index;

        json entityJson;
        ComponentSerializer::SerializeEntity(entity, entityJson);

        if (entity.HasComponent<RelationshipComponent>()) {
            auto& rc = entity.GetComponent<RelationshipComponent>();
            if (rc.Parent != entt::null && handleToIndex.count(rc.Parent)) {
                entityJson["ParentIndex"] = handleToIndex[rc.Parent];
            }
        }

        outArray.push_back(entityJson);

        if (entity.HasComponent<RelationshipComponent>()) {
            auto& rc = entity.GetComponent<RelationshipComponent>();
            auto& reg = entity.GetScene()->GetRegistry();
            entt::entity child = rc.FirstChild;
            while (child != entt::null && reg.valid(child)) {
                SerializeEntityRecursive({ child, entity.GetScene() }, outArray, visited, handleToIndex);
                if (!reg.all_of<RelationshipComponent>(child)) break;
                child = reg.get<RelationshipComponent>(child).NextSibling;
            }
        }
    }

    void PrefabSerializer::Serialize(Entity entity, const std::string& filepath) {
        auto ar = Archive::OpenWrite(filepath);
        if (!ar) return;
        auto& prefab = ar->Raw();
        prefab["entities"] = json::array();
        std::unordered_set<entt::entity> visited;
        std::unordered_map<entt::entity, int> handleToIndex;
        SerializeEntityRecursive(entity, prefab["entities"], visited, handleToIndex);
        ar->Save();
    }

    std::string PrefabSerializer::SerializeToString(Entity entity) {
        json prefab;
        prefab["entities"] = json::array();
        std::unordered_set<entt::entity> visited;
        std::unordered_map<entt::entity, int> handleToIndex;
        SerializeEntityRecursive(entity, prefab["entities"], visited, handleToIndex);
        return prefab.dump();
    }

    nlohmann::json PrefabSerializer::SerializeToJSON(Entity entity) {
        json prefab;
        prefab["entities"] = json::array();
        std::unordered_set<entt::entity> visited;
        std::unordered_map<entt::entity, int> handleToIndex;
        SerializeEntityRecursive(entity, prefab["entities"], visited, handleToIndex);
        return prefab;
    }

    Entity PrefabSerializer::DeserializeFromJSON(Scene* scene, const nlohmann::json& j, bool preserveUUIDs) {
        try {
            if (!scene || !j.contains("entities") || !j["entities"].is_array()) return {};

            std::vector<Entity> createdEntities;
            createdEntities.reserve(j["entities"].size());
            std::unordered_map<uint64_t, Entity> prefabIdMap;
            for (auto& entityJson : j["entities"]) {
                Entity entity = scene->CreateEntity();
                ComponentSerializer::DeserializeEntity(entity, entityJson);

                uint64_t oldUuid = entity.HasComponent<IDComponent>() ? static_cast<uint64_t>(entity.GetComponent<IDComponent>().ID) : 0ULL;
                if (oldUuid != 0ULL) {
                    prefabIdMap[oldUuid] = entity;
                }

                if (!preserveUUIDs) {
                    UUID newUUID;
                    if (entity.HasComponent<IDComponent>()) {
                        scene->UnregisterEntityUUID(entity.GetComponent<IDComponent>().ID);
                        entity.GetComponent<IDComponent>().ID = newUUID;
                    } else {
                        entity.AddComponent<IDComponent>(newUUID);
                    }
                    scene->RegisterEntityUUID(newUUID, entity.GetHandle());
                } else {
                    if (entity.HasComponent<IDComponent>()) {
                        scene->RegisterEntityUUID(entity.GetComponent<IDComponent>().ID, entity.GetHandle());
                    }
                }
                createdEntities.push_back(entity);
            }

            for (size_t i = 0; i < createdEntities.size(); i++) {
                const auto& entityJson = j["entities"][i];
                if (entityJson.contains("ParentIndex") && entityJson["ParentIndex"].is_number_integer()) {
                    int parentIdx = entityJson["ParentIndex"].get<int>();
                    if (parentIdx >= 0 && parentIdx < (int)createdEntities.size() && parentIdx != (int)i) {
                        scene->ParentEntity(createdEntities[i], createdEntities[parentIdx]);
                    }
                } else if (i > 0) {
                    // Backward compatibility fallback for legacy prefabs
                    scene->ParentEntity(createdEntities[i], createdEntities[0]);
                }

                if (createdEntities[i].HasComponent<BlueprintComponent>() && entityJson.contains("BlueprintComponent")) {
                    const auto& bpJson = entityJson["BlueprintComponent"];
                    if (bpJson.contains("PropertyOverrides") && bpJson["PropertyOverrides"].is_object()) {
                        auto& bc = createdEntities[i].GetComponent<BlueprintComponent>();
                        for (auto it = bpJson["PropertyOverrides"].begin(); it != bpJson["PropertyOverrides"].end(); ++it) {
                            const auto& entry = it.value();
                            if (entry.is_object() && entry.value("type", "") == "entity") {
                                uint64_t uuid = entry.value("uuid", 0ULL);
                                if (uuid == 0ULL) {
                                    bc.PropertyOverrides[it.key()] = Entity{};
                                } else if (auto mapIt = prefabIdMap.find(uuid); mapIt != prefabIdMap.end()) {
                                    bc.PropertyOverrides[it.key()] = mapIt->second;
                                } else {
                                    bc.PropertyOverrides[it.key()] = scene->FindEntityByUUID(UUID(uuid));
                                }
                            }
                        }
                    }
                }
            }

            return createdEntities.empty() ? Entity{} : createdEntities[0];
        } catch (...) {
            return {};
        }
    }

    Entity PrefabSerializer::DeserializeFromString(Scene* scene, const std::string& jsonString, bool preserveUUIDs) {
        try {
            json j = json::parse(jsonString);
            return DeserializeFromJSON(scene, j, preserveUUIDs);
        } catch (...) {
            return {};
        }
    }

    Entity PrefabSerializer::Deserialize(Scene* scene, const std::string& filepath, bool preserveUUIDs) {
        auto ar = Archive::OpenRead(filepath);
        if (!ar || !ar->IsValid()) return {};
        return DeserializeFromJSON(scene, ar->Raw(), preserveUUIDs);
    }

}
