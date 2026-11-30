#pragma once
#include "Engivix/Core.h"
#include "Engivix/Scene/Entity.h"
#include <nlohmann/json_fwd.hpp>

namespace Engivix {

    class ENGIVIX_API ComponentSerializer
    {
    public:
        static void SerializeEntity(Entity entity, nlohmann::json& outJson);
        static void DeserializeEntity(Entity entity, const nlohmann::json& json, uint32_t sceneVersion = 2);
    };

}
