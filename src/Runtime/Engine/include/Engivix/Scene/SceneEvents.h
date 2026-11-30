#pragma once

#include "Engivix/Events.h"
#include "Engivix/Core/UUID.h"
#include <entt/entt.hpp>
#include <nlohmann/json.hpp>
#include <string>
#include <memory>

namespace Engivix {

    class Scene;

    struct SceneLoadedEvent : public Event
    {
        SceneLoadedEvent(std::shared_ptr<Scene> sceneContext, const std::string& levelPath)
            : SceneContext(sceneContext), LevelPath(levelPath) {}

        std::shared_ptr<Scene> SceneContext;
        std::string LevelPath;

        EVENT_CLASS_BOILERPLATE(SceneLoaded)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Scene; }
    };

    struct EntityCreatedEvent : public Event
    {
        EntityCreatedEvent(entt::entity entity, Scene* sceneContext)
            : Entity(entity), SceneContext(sceneContext) {}

        entt::entity Entity;
        Scene* SceneContext;

        EVENT_CLASS_BOILERPLATE(EntityCreated)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Entity | EventCategory::Scene; }
        virtual EventPriority GetPriority() const override { return EventPriority::High; }
    };

    struct EntityDestroyedEvent : public Event
    {
        EntityDestroyedEvent(entt::entity entity, Scene* sceneContext)
            : Entity(entity), SceneContext(sceneContext) {}

        entt::entity Entity;
        Scene* SceneContext;

        EVENT_CLASS_BOILERPLATE(EntityDestroyed)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Entity | EventCategory::Scene; }
        virtual EventPriority GetPriority() const override { return EventPriority::High; }
    };

    struct SceneDeltaEvent : public Event
    {
        SceneDeltaEvent(UUID entityID, const std::string& componentType, const nlohmann::json& patch)
            : EntityID(entityID), ComponentType(componentType), Patch(patch) {}

        SceneDeltaEvent(entt::entity entityHandle, const std::string& componentType, const nlohmann::json& patch)
            : EntityID(static_cast<uint64_t>(entityHandle)), ComponentType(componentType), Patch(patch) {}

        UUID EntityID;
        std::string ComponentType;
        nlohmann::json Patch;

        EVENT_CLASS_BOILERPLATE(SceneDelta)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Application | EventCategory::Scene; }
    };

}
