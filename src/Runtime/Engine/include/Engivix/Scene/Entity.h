#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/UUID.h"
#include "Scene.h"
#include <entt/entt.hpp>
#include <utility>

namespace Engivix {
    class ENGIVIX_API Entity
    {
    public:
        Entity() = default;
        Entity(entt::entity handle, Scene* scene);

        template<typename T, typename... Args>
        T& AddComponent(Args&&... args)
        {
            ENG_CHECK(IsValid(), "Entity wrapper accessed invalid Scene or destroyed entity handle!");
            return m_Scene->GetRegistry().emplace_or_replace<T>(m_EntityHandle, std::forward<Args>(args)...);
        }

        template<typename T, typename... Args>
        T& AddOrReplaceComponent(Args&&... args)
        {
            ENG_CHECK(IsValid(), "Entity wrapper accessed invalid Scene or destroyed entity handle!");
            return m_Scene->GetRegistry().emplace_or_replace<T>(m_EntityHandle, std::forward<Args>(args)...);
        }

        template<typename T>
        T& GetComponent()
        {
            ENG_CHECK(IsValid(), "Entity wrapper accessed invalid Scene or destroyed entity handle!");
            return m_Scene->GetRegistry().get<T>(m_EntityHandle);
        }

        template<typename T>
        const T& GetComponent() const
        {
            ENG_CHECK(IsValid(), "Entity wrapper accessed invalid Scene or destroyed entity handle!");
            return m_Scene->GetRegistry().get<T>(m_EntityHandle);
        }

        template<typename T>
        bool HasComponent() const
        {
            if (!IsValid()) return false;
            return m_Scene->GetRegistry().all_of<T>(m_EntityHandle);
        }

        template<typename T>
        void RemoveComponent()
        {
            ENG_CHECK(IsValid(), "Entity wrapper accessed invalid Scene or destroyed entity handle!");
            m_Scene->GetRegistry().remove<T>(m_EntityHandle);
        }

        Scene* GetScene() const { return Scene::IsSceneActive(m_Scene) ? m_Scene : nullptr; }
        [[nodiscard]] Scene* GetRawScene() const noexcept { return m_Scene; }
        [[nodiscard]] entt::entity GetHandle() const noexcept { return m_EntityHandle; }
        UUID GetUUID() const;

        void SetParent(Entity parent) 
        { 
            ENG_CHECK(IsValid(), "Entity wrapper accessed invalid Scene or destroyed entity handle!");
            m_Scene->ParentEntity(*this, parent); 
        }
        void Unparent() 
        { 
            ENG_CHECK(IsValid(), "Entity wrapper accessed invalid Scene or destroyed entity handle!");
            m_Scene->UnparentEntity(*this); 
        }

        Entity GetParent() const;
        Entity GetChild(const std::string& name) const;
        Entity GetNode(const std::string& path) const;

        glm::mat4 GetWorldTransform() const;
        void SetWorldTransform(const glm::vec3& worldTranslation, const glm::quat& worldRotation);
        void SetWorldTransform(const glm::mat4& worldTransform);

        bool IsValid() const;

        operator bool() const { return IsValid(); }
        operator entt::entity() const { return m_EntityHandle; }
        [[nodiscard]] bool operator==(const Entity& other) const noexcept { return m_EntityHandle == other.m_EntityHandle && m_Scene == other.m_Scene; }
        [[nodiscard]] bool operator!=(const Entity& other) const noexcept { return !(*this == other); }

    private:
        entt::entity m_EntityHandle{ entt::null };
        Scene* m_Scene = nullptr;

        friend class Scene;
    };
}
