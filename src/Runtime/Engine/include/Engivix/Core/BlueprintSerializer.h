#pragma once
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Core/BlueprintAsset.h"
#include <nlohmann/json.hpp>
#include <string>
#include <memory>

namespace Engivix {

    class ENGIVIX_API BlueprintSerializer {
    public:
        static void Serialize(const std::string& filePath, const Ref<BlueprintAsset>& blueprint);
        static bool Deserialize(const std::string& filePath, Ref<BlueprintAsset>& blueprint);
        
        static void SerializeRuntimeGraph(nlohmann::json& j, const RuntimeGraph* graph);
        static void DeserializeRuntimeGraph(const nlohmann::json& j, RuntimeGraph* graph);
    };

}
