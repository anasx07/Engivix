#pragma once
#include "Engivix/Scene/Entity.h"
#include <string>
#include <nlohmann/json.hpp>

namespace Engivix {

    class ENGIVIX_API PrefabSerializer {
    public:
        /**
         * Serializes an entity and its entire hierarchy to a .exprefab file.
         */
        static void Serialize(Entity entity, const std::string& filepath);
        static std::string SerializeToString(Entity entity);
        static nlohmann::json SerializeToJSON(Entity entity);

        static Entity Deserialize(Scene* scene, const std::string& filepath, bool preserveUUIDs = false);
        static Entity DeserializeFromString(Scene* scene, const std::string& jsonString, bool preserveUUIDs = false);
        static Entity DeserializeFromJSON(Scene* scene, const nlohmann::json& j, bool preserveUUIDs = false);
    };

}