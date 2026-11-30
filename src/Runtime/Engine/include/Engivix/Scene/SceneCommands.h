#pragma once
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Scene/ComponentReflection.h"
#include "Engivix/Events.h"
#include "Engivix/Scene/SceneEvents.h"
#include "Engivix/Core/EventBus.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/SceneManager.h"
#include <memory>
#include <vector>
#include <string>

namespace Engivix {

    template<typename Component, typename ValueType>
    class ComponentChangeCommand : public ICommand {
    public:
        ComponentChangeCommand(std::shared_ptr<Scene> scene, entt::entity entity, ValueType Component::* member, const ValueType& newValue)
            : m_Scene(scene), m_Entity(entity), m_Member(member), m_NewValue(newValue) 
        {
            if (m_Scene && m_Scene->GetRegistry().valid(m_Entity)) {
                auto& comp = m_Scene->GetRegistry().get<Component>(m_Entity);
                m_OldValue = comp.*m_Member;
            }
        }

        void Execute() override {
            if (m_Scene && m_Scene->GetRegistry().valid(m_Entity)) {
                auto& comp = m_Scene->GetRegistry().get<Component>(m_Entity);
                comp.*m_Member = m_NewValue;

                if (Service<SceneManager>::IsRegistered()) {
                    auto& sm = Service<SceneManager>::Get();
                    if (sm.IsPlaying()) {
                        UUID u = m_Scene->GetRegistry().all_of<IDComponent>(m_Entity) ? m_Scene->GetRegistry().get<IDComponent>(m_Entity).ID : UUID();
                        sm.MarkSimulationEntityModified(u);
                    }
                }
            }
        }

        void Undo() override {
            if (m_Scene && m_Scene->GetRegistry().valid(m_Entity)) {
                auto& comp = m_Scene->GetRegistry().get<Component>(m_Entity);
                comp.*m_Member = m_OldValue;
            }
        }
        
        bool CanMergeWith(const ICommand& other) const override {
            auto otherCmd = dynamic_cast<const ComponentChangeCommand<Component, ValueType>*>(&other);
            return otherCmd && otherCmd->m_Entity == m_Entity && otherCmd->m_Member == m_Member;
        }
        
        void MergeWith(const ICommand& other) override {
            auto otherCmd = dynamic_cast<const ComponentChangeCommand<Component, ValueType>*>(&other);
            if (otherCmd) {
                m_NewValue = otherCmd->m_NewValue;
            }
        }

    private:
        std::shared_ptr<Scene> m_Scene;
        entt::entity m_Entity;
        ValueType Component::* m_Member;
        ValueType m_OldValue;
        ValueType m_NewValue;
    };

    template<typename Component>
    class ComponentReplaceCommand : public ICommand {
    public:
        ComponentReplaceCommand(std::shared_ptr<Scene> scene, entt::entity entity, const Component& newValue)
            : m_Scene(scene), m_Entity(entity), m_NewValue(newValue) 
        {
            if (m_Scene && m_Scene->GetRegistry().valid(m_Entity)) {
                m_OldValue = m_Scene->GetRegistry().get<Component>(m_Entity);
            }
        }

        ComponentReplaceCommand(std::shared_ptr<Scene> scene, entt::entity entity, const Component& oldValue, const Component& newValue)
            : m_Scene(scene), m_Entity(entity), m_OldValue(oldValue), m_NewValue(newValue) {}

        void Execute() override {
            if (m_Scene && m_Scene->GetRegistry().valid(m_Entity)) {
                m_Scene->GetRegistry().get<Component>(m_Entity) = m_NewValue;
                m_Scene->GetRegistry().patch<Component>(m_Entity);

                UUID entityUUID = 0;
                if (m_Scene->GetRegistry().all_of<IDComponent>(m_Entity)) {
                    entityUUID = m_Scene->GetRegistry().get<IDComponent>(m_Entity).ID;
                } else {
                    entityUUID = static_cast<uint32_t>(m_Entity);
                }

                if (Service<SceneManager>::IsRegistered()) {
                    auto& sm = Service<SceneManager>::Get();
                    if (sm.IsPlaying()) {
                        sm.MarkSimulationEntityModified(entityUUID);
                    }
                }

                // Publish generic SceneDeltaEvent on the EventBus
                if (Service<EventBus>::IsRegistered()) {
                    if (m_Patch.empty()) {
                        nlohmann::json oldJ, newJ;
                        Reflect::SerializeToJson(m_OldValue, oldJ);
                        Reflect::SerializeToJson(m_NewValue, newJ);
                        m_Patch = nlohmann::json::diff(oldJ, newJ);
                    }
                    Service<EventBus>::Get().Publish(SceneDeltaEvent{
                        entityUUID,
                        Component::GetTypeName(),
                        m_Patch
                    });
                }
            }
        }

        void Undo() override {
            if (m_Scene && m_Scene->GetRegistry().valid(m_Entity)) {
                m_Scene->GetRegistry().get<Component>(m_Entity) = m_OldValue;
                m_Scene->GetRegistry().patch<Component>(m_Entity);

                // Publish generic SceneDeltaEvent on the EventBus for the inverse patch
                if (Service<EventBus>::IsRegistered()) {
                    if (m_InversePatch.empty()) {
                        nlohmann::json oldJ, newJ;
                        Reflect::SerializeToJson(m_OldValue, oldJ);
                        Reflect::SerializeToJson(m_NewValue, newJ);
                        m_InversePatch = nlohmann::json::diff(newJ, oldJ);
                    }
                    UUID entityUUID = 0;
                    if (m_Scene->GetRegistry().all_of<IDComponent>(m_Entity)) {
                        entityUUID = m_Scene->GetRegistry().get<IDComponent>(m_Entity).ID;
                    } else {
                        entityUUID = static_cast<uint32_t>(m_Entity);
                    }
                    Service<EventBus>::Get().Publish(SceneDeltaEvent{
                        entityUUID,
                        Component::GetTypeName(),
                        m_InversePatch
                    });
                }
            }
        }
        
        bool CanMergeWith(const ICommand& other) const override {
            auto otherCmd = dynamic_cast<const ComponentReplaceCommand<Component>*>(&other);
            return otherCmd && otherCmd->m_Entity == m_Entity;
        }
        
        void MergeWith(const ICommand& other) override {
            auto otherCmd = dynamic_cast<const ComponentReplaceCommand<Component>*>(&other);
            if (otherCmd) {
                m_NewValue = otherCmd->m_NewValue;
                m_Patch.clear();
                m_InversePatch.clear();
            }
        }

    private:
        std::shared_ptr<Scene> m_Scene;
        entt::entity m_Entity;
        Component m_OldValue;
        Component m_NewValue;
        nlohmann::json m_Patch;
        nlohmann::json m_InversePatch;
    };

    class EntityDuplicateCommand : public ICommand {
    public:
        EntityDuplicateCommand(std::shared_ptr<Scene> scene, entt::entity srcEntity)
            : m_Scene(scene), m_SrcEntity(srcEntity), m_NewEntity(entt::null) {}

        void Execute() override {
            if (!m_Scene) return;

            if (m_StoredData.empty()) {
                // First execution: serialize the source entity and duplicate it
                Entity src = { m_SrcEntity, m_Scene.get() };
                m_StoredData = PrefabSerializer::SerializeToJSON(src);
                Entity duplicate = m_Scene->DuplicateEntity(src);
                m_NewEntity = duplicate.GetHandle();
            } else {
                // Redo execution: restore the duplicate from the stored snapshot (fresh UUID)
                Entity newEntity = PrefabSerializer::DeserializeFromJSON(m_Scene.get(), m_StoredData, false);
                m_NewEntity = newEntity.GetHandle();
            }
        }

        void Undo() override {
            if (m_Scene && m_Scene->GetRegistry().valid(m_NewEntity)) {
                m_Scene->DestroyEntity({ m_NewEntity, m_Scene.get() });
            }
        }

        entt::entity GetNewEntity() const { return m_NewEntity; }

    private:
        std::shared_ptr<Scene> m_Scene;
        entt::entity m_SrcEntity;
        entt::entity m_NewEntity;
        nlohmann::json m_StoredData;
    };

    class EntityCreateCommand : public ICommand {
    public:
        EntityCreateCommand(std::shared_ptr<Scene> scene, entt::entity entity)
            : m_Scene(scene), m_Entity(entity) {
            Entity e = { entity, scene.get() };
            m_StoredData = PrefabSerializer::SerializeToJSON(e);
        }

        void Execute() override {
            if (m_Scene && !m_Scene->GetRegistry().valid(m_Entity)) {
                Entity e = PrefabSerializer::DeserializeFromJSON(m_Scene.get(), m_StoredData, true);
                m_Entity = e.GetHandle();
            }
        }

        void Undo() override {
            if (m_Scene && m_Scene->GetRegistry().valid(m_Entity)) {
                m_Scene->DestroyEntity({ m_Entity, m_Scene.get() });
            }
        }

        entt::entity GetEntity() const { return m_Entity; }

    private:
        std::shared_ptr<Scene> m_Scene;
        entt::entity m_Entity;
        nlohmann::json m_StoredData;
    };

    class EntityDeleteCommand : public ICommand {
    public:
        EntityDeleteCommand(std::shared_ptr<Scene> scene, entt::entity entity)
            : m_Scene(scene), m_Entity(entity) {
            if (entity != entt::null) {
                m_StoredData = PrefabSerializer::SerializeToJSON(Entity{ entity, scene.get() });
            }
        }

        void Execute() override {
            if (m_Scene && m_Scene->GetRegistry().valid(m_Entity)) {
                m_StoredData = PrefabSerializer::SerializeToJSON(Entity{ m_Entity, m_Scene.get() });
                m_Scene->DestroyEntity({ m_Entity, m_Scene.get() });
            }
        }

        void Undo() override {
            if (m_Scene && !m_StoredData.empty()) {
                Entity e = PrefabSerializer::DeserializeFromJSON(m_Scene.get(), m_StoredData, true);
                m_Entity = e.GetHandle();
            }
        }

    private:
        std::shared_ptr<Scene> m_Scene;
        entt::entity m_Entity;
        nlohmann::json m_StoredData;
    };

    class EntityReparentCommand : public ICommand {
    public:
        EntityReparentCommand(std::shared_ptr<Scene> scene, entt::entity child, entt::entity newParent)
            : m_Scene(scene), m_Child(child), m_NewParent(newParent), m_OldParent(entt::null)
        {
            if (m_Scene && m_Scene->GetRegistry().valid(m_Child)) {
                if (m_Scene->GetRegistry().all_of<RelationshipComponent>(m_Child)) {
                    m_OldParent = m_Scene->GetRegistry().get<RelationshipComponent>(m_Child).Parent;
                }
            }
        }

        void Execute() override {
            if (!m_Scene || !m_Scene->GetRegistry().valid(m_Child)) return;
            Entity childEntity{ m_Child, m_Scene.get() };
            if (m_NewParent != entt::null && m_Scene->GetRegistry().valid(m_NewParent)) {
                Entity parentEntity{ m_NewParent, m_Scene.get() };
                m_Scene->ParentEntity(childEntity, parentEntity);
            } else {
                m_Scene->UnparentEntity(childEntity);
            }

            if (Service<SceneManager>::IsRegistered()) {
                auto& sm = Service<SceneManager>::Get();
                if (sm.IsPlaying()) {
                    UUID u = m_Scene->GetRegistry().all_of<IDComponent>(m_Child) ? m_Scene->GetRegistry().get<IDComponent>(m_Child).ID : UUID();
                    sm.MarkSimulationEntityModified(u);
                }
            }
        }

        void Undo() override {
            if (!m_Scene || !m_Scene->GetRegistry().valid(m_Child)) return;
            Entity childEntity{ m_Child, m_Scene.get() };
            if (m_OldParent != entt::null && m_Scene->GetRegistry().valid(m_OldParent)) {
                Entity oldParentEntity{ m_OldParent, m_Scene.get() };
                m_Scene->ParentEntity(childEntity, oldParentEntity);
            } else {
                m_Scene->UnparentEntity(childEntity);
            }

            if (Service<SceneManager>::IsRegistered()) {
                auto& sm = Service<SceneManager>::Get();
                if (sm.IsPlaying()) {
                    UUID u = m_Scene->GetRegistry().all_of<IDComponent>(m_Child) ? m_Scene->GetRegistry().get<IDComponent>(m_Child).ID : UUID();
                    sm.MarkSimulationEntityModified(u);
                }
            }
        }

        std::string GetDescription() const override {
            if (m_NewParent != entt::null) {
                return "Attach Entity to Parent";
            }
            return "Detach Entity to Root";
        }

    private:
        std::shared_ptr<Scene> m_Scene;
        entt::entity m_Child;
        entt::entity m_NewParent;
        entt::entity m_OldParent;
    };

}
