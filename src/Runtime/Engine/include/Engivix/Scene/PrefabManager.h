#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include <string>
#include <vector>

namespace Engivix {

    class ENGIVIX_API PrefabManager {
    public:
        /**
         * Creates a .exprefab asset file from an entity (and its children hierarchy),
         * and links the entity as an instance of this prefab.
         */
        static bool CreatePrefabFromEntity(Entity entity, const std::string& filepath);

        /**
         * Instantiates a prefab into a scene with a given transform, attaching PrefabComponent.
         */
        static Entity InstantiatePrefab(
            Scene* scene,
            const std::string& filepath,
            const glm::vec3& position = glm::vec3(0.0f),
            const glm::vec3& rotation = glm::vec3(0.0f),
            const glm::vec3& scale = glm::vec3(1.0f)
        );

        /**
         * Synchronizes a single prefab instance with its source .exprefab file on disk,
         * updating components and hierarchy while respecting instance overrides.
         */
        static bool SyncPrefabInstance(Entity instance);

        /**
         * Scans all entities in the scene and updates any instance matching the given prefab path.
         * Returns the number of updated instances.
         */
        static uint32_t PropagatePrefabChanges(Scene* scene, const std::string& filepath);

        /**
         * Synchronizes all prefab instances in the scene with their respective disk assets.
         */
        static uint32_t SyncAllInScene(Scene* scene);

        /**
         * Reverts an instance to match its source prefab on disk, discarding any overrides.
         */
        static bool RevertToPrefab(Entity instance);

        /**
         * Writes modifications from this instance back into the source .exprefab asset file,
         * and propagates the changes to all other instances in the scene.
         */
        static bool ApplyInstanceToPrefab(Entity instance);
    };

}
