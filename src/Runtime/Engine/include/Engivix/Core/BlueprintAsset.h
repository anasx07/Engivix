#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Asset.h"
#include <string>
#include <vector>
#include <variant>
#include <memory>

#include "Engivix/Core/BlueprintRuntime.h"

#include <glm/glm.hpp>

namespace Engivix {

    enum class BlueprintVariableType : uint8_t {
        Float,
        Int,
        Bool,
        String,
        Vector3,
        Component,
        Actor,
        Asset
    };

    enum class ComponentType : uint8_t {
        StaticMesh, Camera, LightDirectional, LightPoint, LightSpot, Audio, CollisionBox, CollisionSphere, CollisionCapsule, ParticleSystem
    };

    struct BlueprintVariable {
        UUID Id;
        std::string Name;
        BlueprintVariableType Type = BlueprintVariableType::Float;
        std::string DefaultValue;
        std::string Category = "Default";
        std::string Tooltip = "";
        bool IsInstanceEditable = false;
    };

    struct BlueprintFunction {
        std::string Name;
        std::vector<BlueprintVariable> Inputs;
        std::vector<BlueprintVariable> Outputs;
        std::vector<BlueprintVariable> LocalVariables;
        std::shared_ptr<RuntimeGraph> Graph; // Sub-graph for function body
    };

    class ENGIVIX_API BlueprintAsset : public Asset {
    public:
        struct BlueprintComponentNode {
            UUID Id;
            std::string Name;
            ComponentType Type = ComponentType::StaticMesh;
            std::string AssetPath;
            std::string MaterialPath;
            glm::vec3 Position = {0.0f, 0.0f, 0.0f};
            glm::vec3 Rotation = {0.0f, 0.0f, 0.0f};
            glm::vec3 Scale = {1.0f, 1.0f, 1.0f};
            UUID ParentId = 0; // 0 means attached to implicit Root
        };

        std::string BlueprintName;
        std::string ParentBlueprintPath;
        uint32_t Version = 1;
        std::vector<std::string> EventDispatchers;
        std::vector<std::string> ComponentTypes; // Deprecated, kept for backwards compatibility
        std::vector<BlueprintComponentNode> Components;
        std::vector<BlueprintVariable> Variables;
        std::vector<BlueprintFunction> Functions;
        std::shared_ptr<BlueprintGeneratedClass> GeneratedClass; // Runtime graph and execution logic

        std::string EditorData; // Raw JSON string storing the Editor-only UI graph data

        BlueprintAsset() { GeneratedClass = std::make_shared<BlueprintGeneratedClass>(); }

        virtual size_t GetMemoryUsage() const override {
            return sizeof(BlueprintAsset) + BlueprintName.capacity() + EditorData.capacity() +
                   Components.size() * sizeof(BlueprintComponentNode) +
                   Variables.size() * sizeof(BlueprintVariable) +
                   Functions.size() * sizeof(BlueprintFunction);
        }
    };

}
