#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Scene.h"
#include <algorithm>

namespace Engivix {

    static entt::entity FindSceneUniqueNodeInternal(entt::registry& registry, entt::entity current, std::string_view uniqueTag, int depth = 0) {
        if (current == entt::null || !registry.valid(current) || uniqueTag.empty() || depth > 256) return entt::null;

        if (registry.all_of<TagComponent>(current)) {
            const auto& tag = registry.get<TagComponent>(current).Tag;
            const bool matches = (tag == uniqueTag) ||
                (!uniqueTag.starts_with('%') && tag.size() == uniqueTag.size() + 1 &&
                 tag[0] == '%' && std::string_view(tag).substr(1) == uniqueTag);
            if (matches) {
                return current;
            }
        }

        if (registry.all_of<RelationshipComponent>(current)) {
            const auto& rc = registry.get<RelationshipComponent>(current);
            entt::entity child = rc.FirstChild;
            while (child != entt::null && registry.valid(child)) {
                auto found = FindSceneUniqueNodeInternal(registry, child, uniqueTag, depth + 1);
                if (found != entt::null) return found;
                if (!registry.all_of<RelationshipComponent>(child)) break;
                child = registry.get<RelationshipComponent>(child).NextSibling;
            }
        }

        return entt::null;
    }

    static entt::entity FindHierarchyRoot(entt::registry& registry, entt::entity current) {
        entt::entity root = current;
        int depth = 0;
        while (root != entt::null && registry.valid(root) && depth++ < 256) {
            if (registry.all_of<RelationshipComponent>(root)) {
                entt::entity parent = registry.get<RelationshipComponent>(root).Parent;
                if (parent == entt::null || !registry.valid(parent)) break;
                root = parent;
            } else {
                break;
            }
        }
        return root;
    }

    Entity::Entity(entt::entity handle, Scene* scene)
        : m_EntityHandle(handle), m_Scene(scene)
    {
    }

    bool Entity::IsValid() const {
        return m_Scene != nullptr && 
               m_EntityHandle != entt::null && 
               Scene::IsSceneActive(m_Scene) && 
               m_Scene->GetRegistry().valid(m_EntityHandle);
    }

    UUID Entity::GetUUID() const {
        if (!IsValid()) return UUID(0);
        if (m_Scene->GetRegistry().all_of<IDComponent>(m_EntityHandle)) {
            return m_Scene->GetRegistry().get<IDComponent>(m_EntityHandle).ID;
        }
        return UUID(0);
    }

    Entity Entity::GetParent() const {
        if (!IsValid()) return Entity();
        if (m_Scene->GetRegistry().all_of<RelationshipComponent>(m_EntityHandle)) {
            auto& rc = m_Scene->GetRegistry().get<RelationshipComponent>(m_EntityHandle);
            if (rc.Parent != entt::null) {
                return Entity(rc.Parent, m_Scene);
            }
        }
        return Entity();
    }

    Entity Entity::GetChild(const std::string& name) const {
        if (!IsValid()) return Entity();
        if (m_Scene->GetRegistry().all_of<RelationshipComponent>(m_EntityHandle)) {
            auto& rc = m_Scene->GetRegistry().get<RelationshipComponent>(m_EntityHandle);
            entt::entity childHandle = rc.FirstChild;
            while (childHandle != entt::null) {
                Entity child(childHandle, m_Scene);
                if (child.HasComponent<TagComponent>()) {
                    if (child.GetComponent<TagComponent>().Tag == name) {
                        return child;
                    }
                }
                if (m_Scene->GetRegistry().all_of<RelationshipComponent>(childHandle)) {
                    childHandle = m_Scene->GetRegistry().get<RelationshipComponent>(childHandle).NextSibling;
                } else {
                    break;
                }
            }
        }
        return Entity();
    }

    Entity Entity::GetNode(const std::string& path) const {
        if (!IsValid() || path.empty()) return Entity();

        // 1. Check path cache on this entity
        if (m_Scene->GetRegistry().all_of<NodePathCacheComponent>(m_EntityHandle)) {
            auto& cache = m_Scene->GetRegistry().get<NodePathCacheComponent>(m_EntityHandle);
            auto it = cache.CachedPaths.find(path);
            if (it != cache.CachedPaths.end()) {
                Entity cached(it->second, m_Scene);
                if (cached.IsValid()) {
                    return cached; // Blazing-fast O(1) cache hit!
                } else {
                    cache.CachedPaths.erase(it);
                }
            }
        }

        Entity resolvedEntity;

        // 2. Scene Unique Node query (path starts with '%')
        if (path[0] == '%') {
            entt::entity rootHandle = FindHierarchyRoot(m_Scene->GetRegistry(), m_EntityHandle);
            if (rootHandle != entt::null) {
                auto& rootCache = m_Scene->GetRegistry().get_or_emplace<NodePathCacheComponent>(rootHandle);
                auto it = rootCache.CachedPaths.find(path);
                if (it != rootCache.CachedPaths.end()) {
                    Entity cached(it->second, m_Scene);
                    if (cached.IsValid()) {
                        resolvedEntity = cached;
                    } else {
                        rootCache.CachedPaths.erase(it);
                    }
                }

                if (!resolvedEntity) {
                    entt::entity foundHandle = FindSceneUniqueNodeInternal(m_Scene->GetRegistry(), rootHandle, path);
                    if (foundHandle != entt::null) {
                        resolvedEntity = Entity(foundHandle, m_Scene);
                        rootCache.CachedPaths[path] = foundHandle;
                    }
                }
            }
        } else {
            // 3. Normal relative Path Resolution
            Entity current = *this;
            size_t start = 0;
            while (start < path.length()) {
                size_t end = path.find('/', start);
                std::string part = (end == std::string::npos) ? path.substr(start) : path.substr(start, end - start);
                
                if (part == "..") {
                    current = current.GetParent();
                } else if (part != "." && !part.empty()) {
                    current = current.GetChild(part);
                }

                if (!current) break;
                if (end == std::string::npos) break;
                start = end + 1;
            }
            resolvedEntity = current;
        }

        // 4. Cache the successfully resolved entity on this entity lazily!
        if (resolvedEntity.IsValid()) {
            auto& cache = m_Scene->GetRegistry().get_or_emplace<NodePathCacheComponent>(m_EntityHandle);
            cache.CachedPaths[path] = resolvedEntity.GetHandle();
        }

        return resolvedEntity;
    }

    glm::mat4 Entity::GetWorldTransform() const {
        if (!IsValid() || !m_Scene) return glm::mat4(1.0f);
        return m_Scene->GetWorldTransform(m_EntityHandle);
    }

    void Entity::SetWorldTransform(const glm::vec3& worldTranslation, const glm::quat& worldRotation) {
        if (!IsValid() || !m_Scene || !HasComponent<TransformComponent>()) return;
        auto& tc = GetComponent<TransformComponent>();

        if (HasComponent<RelationshipComponent>()) {
            entt::entity parent = GetComponent<RelationshipComponent>().Parent;
            if (parent != entt::null && m_Scene->GetRegistry().valid(parent)) {
                glm::mat4 parentWorld = m_Scene->GetWorldTransform(parent);
                glm::mat4 childWorld = glm::translate(glm::mat4(1.0f), worldTranslation) * glm::mat4_cast(worldRotation);
                glm::mat4 childLocal = glm::inverse(parentWorld) * childWorld;

                glm::vec3 localScale;
                glm::quat localRot;
                DecomposeTransform(childLocal, tc.Translation, localRot, localScale);
                tc.SetRotation(localRot);
                tc.LastCheckedRotation = tc.Rotation;
                tc.PrevTranslation = tc.Translation;
                tc.PrevOrientation = tc.GetOrientation();
                return;
            }
        }

        tc.Translation = worldTranslation;
        tc.SetRotation(worldRotation);
        tc.LastCheckedRotation = tc.Rotation;
        tc.PrevTranslation = tc.Translation;
        tc.PrevOrientation = tc.GetOrientation();
    }

    void Entity::SetWorldTransform(const glm::mat4& worldTransform) {
        if (!IsValid() || !m_Scene || !HasComponent<TransformComponent>()) return;
        glm::vec3 pos;
        glm::quat rot;
        glm::vec3 scale;
        DecomposeTransform(worldTransform, pos, rot, scale);
        SetWorldTransform(pos, rot);
    }
}
