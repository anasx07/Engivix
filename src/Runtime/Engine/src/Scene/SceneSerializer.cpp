#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ComponentSerializer.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/Archive.h"
#include "Engivix/Core/AssetManager.h"
#include <unordered_map>

namespace Engivix {

    static constexpr uint32_t SCENE_SERIALIZE_VERSION = 3;

    SceneSerializer::SceneSerializer(const std::shared_ptr<Scene>& scene)
        : m_Scene(scene) {}

    void SceneSerializer::Serialize(const std::string& filepath) {
        auto ar = Archive::OpenWrite(filepath);
        ar->SetVersion(SCENE_SERIALIZE_VERSION);
        auto& j = ar->Raw();

        j["type"] = "Level";
        j["skyEnabled"] = m_Scene->IsSkyEnabled();
        j["entities"] = nlohmann::json::array();

        auto view = m_Scene->m_Registry.view<entt::entity>();
        for (auto entityID : view) {
            Entity entity = { entityID, m_Scene.get() };
            if (!entity) continue;

            // Never serialize spawned blueprint or prefab child entities; they are reconstructed dynamically from the source template
            if (entity.HasComponent<BlueprintChildComponent>() || entity.HasComponent<PrefabChildComponent>()) continue;

            nlohmann::json entityJson;
            UUID uuid = entity.HasComponent<IDComponent>() ? entity.GetComponent<IDComponent>().ID : UUID();
            entityJson["entity"] = static_cast<uint64_t>(uuid);

            ComponentSerializer::SerializeEntity(entity, entityJson);

            if (entity.HasComponent<RelationshipComponent>()) {
                auto& rc = entity.GetComponent<RelationshipComponent>();
                auto getUUIDOrRaw = [&](entt::entity e) -> uint64_t {
                    if (e == entt::null || !m_Scene->GetRegistry().valid(e)) return static_cast<uint64_t>(entt::null);
                    if (m_Scene->GetRegistry().all_of<BlueprintChildComponent>(e) || m_Scene->GetRegistry().all_of<PrefabChildComponent>(e)) {
                        return static_cast<uint64_t>(entt::null);
                    }
                    if (m_Scene->GetRegistry().all_of<IDComponent>(e)) {
                        return static_cast<uint64_t>(m_Scene->GetRegistry().get<IDComponent>(e).ID);
                    }
                    return static_cast<uint64_t>(e);
                };

                auto getNextValidSerialized = [&](entt::entity e, bool forward) -> entt::entity {
                    entt::entity curr = e;
                    while (curr != entt::null && m_Scene->GetRegistry().valid(curr)) {
                        if (!m_Scene->GetRegistry().all_of<BlueprintChildComponent>(curr) && !m_Scene->GetRegistry().all_of<PrefabChildComponent>(curr)) {
                            return curr;
                        }
                        if (!m_Scene->GetRegistry().all_of<RelationshipComponent>(curr)) {
                            break;
                        }
                        auto& currRc = m_Scene->GetRegistry().get<RelationshipComponent>(curr);
                        curr = forward ? currRc.NextSibling : currRc.PrevSibling;
                    }
                    return entt::null;
                };

                entt::entity fc = getNextValidSerialized(rc.FirstChild, true);
                entt::entity ns = getNextValidSerialized(rc.NextSibling, true);
                entt::entity ps = getNextValidSerialized(rc.PrevSibling, false);
                entt::entity parent = rc.Parent;
                if (parent != entt::null && m_Scene->GetRegistry().valid(parent) && (m_Scene->GetRegistry().all_of<BlueprintChildComponent>(parent) || m_Scene->GetRegistry().all_of<PrefabChildComponent>(parent))) {
                    parent = entt::null;
                }

                entityJson["RelationshipComponent"] = {
                    {"Parent", getUUIDOrRaw(parent)},
                    {"FirstChild", getUUIDOrRaw(fc)},
                    {"PrevSibling", getUUIDOrRaw(ps)},
                    {"NextSibling", getUUIDOrRaw(ns)}
                };
            }

            j["entities"].push_back(entityJson);
        }

        if (ar->Save()) {
            ENG_CORE_INFO("Serialized scene to {}", filepath);
        } else {
            ENG_CORE_ERROR("Failed to save scene to {}", filepath);
        }
    }

    bool SceneSerializer::Deserialize(const std::string& filepath) {
        auto ar = Archive::OpenRead(filepath);
        if (!ar || !ar->IsValid()) {
            ENG_CORE_ERROR("Failed to open scene file: {}", filepath);
            return false;
        }

        uint32_t version = ar->GetVersion();
        auto& j = ar->Raw();

        if (!j.contains("entities") || !j["entities"].is_array()) {
            ENG_CORE_ERROR("Invalid scene format in {}", filepath);
            return false;
        }

        if (j.contains("skyEnabled")) {
            m_Scene->SetSkyEnabled(j["skyEnabled"].get<bool>());
        } else {
            m_Scene->SetSkyEnabled(true);
        }

        // Migration: V1 didn't store version
        if (version == 0) version = 1;

        if (version > SCENE_SERIALIZE_VERSION) {
            ENG_CORE_ERROR("SceneSerializer: Failed to deserialize {}. Scene version ({}) is newer than the supported scene version ({})!", filepath, version, SCENE_SERIALIZE_VERSION);
            return false;
        }

        std::unordered_map<uint64_t, entt::entity> idMap;
        idMap[static_cast<uint64_t>(entt::null)] = entt::null;
        idMap[0] = entt::null;

        uint64_t fallbackId = 1000000;
        for (auto& entityJson : j["entities"]) {
            std::string name = "Unnamed Entity";
            if (entityJson.contains("TagComponent") && entityJson["TagComponent"].contains("Tag")) {
                name = entityJson["TagComponent"]["Tag"].get<std::string>();
            }

            uint64_t oldId = 0;
            if (entityJson.contains("IDComponent") && entityJson["IDComponent"].contains("ID")) {
                oldId = entityJson["IDComponent"]["ID"].get<uint64_t>();
            } else if (entityJson.contains("entity")) {
                oldId = entityJson["entity"].get<uint64_t>();
            } else {
                oldId = fallbackId++;
                entityJson["entity"] = oldId;
            }

            Entity entity;
            if (version >= 3 || oldId > 1000000000ULL || (entityJson.contains("IDComponent") && entityJson["IDComponent"].contains("ID"))) {
                entity = m_Scene->CreateEntityWithUUID(UUID(oldId), name);
            } else {
                entity = m_Scene->CreateEntity();
                entity.GetScene()->SetEntityTag(entity, name);
            }

            idMap[oldId] = entity.GetHandle();

            ComponentSerializer::DeserializeEntity(entity, entityJson, version);

            if (entity.HasComponent<IDComponent>()) {
                m_Scene->RegisterEntityUUID(entity.GetComponent<IDComponent>().ID, entity.GetHandle());
            }
        }

        auto resolveId = [&](uint64_t id) -> entt::entity {
            auto it = idMap.find(id);
            return (it != idMap.end()) ? it->second : entt::null;
        };

        bool needsHierarchyRebuild = false;
        size_t repairedLinks = 0;

        for (auto& entityJson : j["entities"]) {
            uint64_t oldId = 0;
            if (entityJson.contains("IDComponent") && entityJson["IDComponent"].contains("ID")) {
                oldId = entityJson["IDComponent"]["ID"].get<uint64_t>();
            } else if (entityJson.contains("entity")) {
                oldId = entityJson["entity"].get<uint64_t>();
            }
            entt::entity newId = resolveId(oldId);
            if (newId == entt::null) continue;
            Entity entity = { newId, m_Scene.get() };

            if (entityJson.contains("RelationshipComponent")) {
                auto rcJson = entityJson["RelationshipComponent"];
                auto& rc = entity.HasComponent<RelationshipComponent>() ? entity.GetComponent<RelationshipComponent>() : entity.AddComponent<RelationshipComponent>();

                constexpr uint64_t kNull64 = static_cast<uint64_t>(entt::null);
                constexpr uint64_t kInvalid64 = std::numeric_limits<uint64_t>::max();
                auto isNonNullRaw = [&](uint64_t v) { return v != kNull64 && v != kInvalid64 && v != 0ULL; };

                uint64_t p = rcJson.value("Parent", kNull64);
                uint64_t fc = rcJson.value("FirstChild", kNull64);
                uint64_t ps = rcJson.value("PrevSibling", kNull64);
                uint64_t ns = rcJson.value("NextSibling", kNull64);

                rc.Parent = resolveId(p);
                rc.FirstChild = resolveId(fc);
                rc.PrevSibling = resolveId(ps);
                rc.NextSibling = resolveId(ns);

                if (isNonNullRaw(p) && rc.Parent == entt::null) { needsHierarchyRebuild = true; repairedLinks++; }
                if (isNonNullRaw(fc) && rc.FirstChild == entt::null) { needsHierarchyRebuild = true; repairedLinks++; }
                if (isNonNullRaw(ps) && rc.PrevSibling == entt::null) { needsHierarchyRebuild = true; repairedLinks++; }
                if (isNonNullRaw(ns) && rc.NextSibling == entt::null) { needsHierarchyRebuild = true; repairedLinks++; }
            }

            if (entity.HasComponent<BlueprintComponent>() && entityJson.contains("BlueprintComponent")) {
                const auto& bpJson = entityJson["BlueprintComponent"];
                if (bpJson.contains("PropertyOverrides") && bpJson["PropertyOverrides"].is_object()) {
                    auto& bc = entity.GetComponent<BlueprintComponent>();
                    for (auto it = bpJson["PropertyOverrides"].begin(); it != bpJson["PropertyOverrides"].end(); ++it) {
                        const auto& entry = it.value();
                        if (entry.is_object() && entry.value("type", "") == "entity") {
                            uint64_t uuid = entry.value("uuid", 0ULL);
                            if (uuid == 0ULL) {
                                bc.PropertyOverrides[it.key()] = Entity{};
                            } else {
                                entt::entity targetHandle = resolveId(uuid);
                                if (targetHandle != entt::null) {
                                    bc.PropertyOverrides[it.key()] = Entity{ targetHandle, m_Scene.get() };
                                } else {
                                    bc.PropertyOverrides[it.key()] = m_Scene->FindEntityByUUID(UUID(uuid));
                                }
                            }
                        }
                    }
                }
            }
        }

        // Auto-heal any dangling RelationshipComponent child/sibling pointers (UE5/Unity-grade scene invariant)
        {
            auto& reg = m_Scene->GetRegistry();
            auto relView = reg.view<RelationshipComponent>();
            std::unordered_map<entt::entity, std::vector<entt::entity>> childrenByParent;

            for (auto ent : relView) {
                auto& rc = relView.get<RelationshipComponent>(ent);
                if (rc.Parent != entt::null && !reg.valid(rc.Parent)) {
                    rc.Parent = entt::null;
                    needsHierarchyRebuild = true;
                    repairedLinks++;
                }
                if (rc.FirstChild != entt::null && (!reg.valid(rc.FirstChild) || !reg.all_of<RelationshipComponent>(rc.FirstChild))) {
                    rc.FirstChild = entt::null;
                    needsHierarchyRebuild = true;
                    repairedLinks++;
                }
                if (rc.PrevSibling != entt::null && (!reg.valid(rc.PrevSibling) || !reg.all_of<RelationshipComponent>(rc.PrevSibling))) {
                    rc.PrevSibling = entt::null;
                    needsHierarchyRebuild = true;
                    repairedLinks++;
                }
                if (rc.NextSibling != entt::null && (!reg.valid(rc.NextSibling) || !reg.all_of<RelationshipComponent>(rc.NextSibling))) {
                    rc.NextSibling = entt::null;
                    needsHierarchyRebuild = true;
                    repairedLinks++;
                }
                if (rc.Parent != entt::null) {
                    childrenByParent[rc.Parent].push_back(ent);
                }
            }

            if (needsHierarchyRebuild || repairedLinks > 0) {
                // Rebuild clean doubly-linked child chains from authoritative Parent pointers
                for (auto ent : relView) {
                    auto& rc = relView.get<RelationshipComponent>(ent);
                    rc.FirstChild = entt::null;
                    rc.PrevSibling = entt::null;
                    rc.NextSibling = entt::null;
                }
                for (auto& [parent, children] : childrenByParent) {
                    if (!reg.valid(parent)) continue;
                    auto& pRc = reg.all_of<RelationshipComponent>(parent)
                        ? reg.get<RelationshipComponent>(parent)
                        : reg.emplace<RelationshipComponent>(parent);
                    pRc.FirstChild = children.front();
                    for (size_t i = 0; i < children.size(); ++i) {
                        auto& cRc = reg.get<RelationshipComponent>(children[i]);
                        cRc.PrevSibling = (i > 0) ? children[i - 1] : entt::null;
                        cRc.NextSibling = (i + 1 < children.size()) ? children[i + 1] : entt::null;
                    }
                }
                ENG_CORE_WARN("SceneSerializer: Auto-repaired {} dangling RelationshipComponent link(s) in '{}'.", repairedLinks, filepath);
            }
        }

        ENG_CORE_INFO("Deserialized scene from {} (v{})", filepath, version);
        return true;
    }

}
