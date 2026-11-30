#pragma once

#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <memory>
#include <unordered_map>
#include <functional>
#include <glm/glm.hpp>
#include "EngivixUI/Editor/GraphNodes/Core/Types/GraphTypes.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"

namespace Engivix {

    using NodeFactory = std::function<Ref<Engivix::UI::GraphNode>()>;

    struct GraphNodeDefinition {
        std::string TypeName;
        std::string DisplayName;
        std::string Category;
        glm::vec4 HeaderColor{0.2f, 0.2f, 0.2f, 1.0f};
        std::string Icon;
        bool IsPure = false;

        struct PinDef {
            std::string Name;
            Engivix::UI::PinType Type;
            bool IsInput;
            std::string DefaultValue;
        };
        std::vector<PinDef> Pins;

        std::string Description = "";
        std::string Tooltip = "";
        std::vector<std::string> Keywords = {};
    };

    class IGraphNodeRegistry {
    public:
        virtual ~IGraphNodeRegistry() = default;
        virtual Ref<Engivix::UI::GraphNode> CreateNode(const std::string& typeName) = 0;
        virtual const GraphNodeDefinition* FindDefinition(const std::string& typeName) const = 0;
        virtual const std::vector<GraphNodeDefinition>& GetDefinitions() const = 0;
    };

    struct BlueprintDomain {};
    struct MaterialDomain {};

    template<typename Domain>
    struct NodeDomainTraits;

    template<>
    struct NodeDomainTraits<BlueprintDomain> {
        static constexpr const char* NodeIdPrefix = "bp_";
    };

    template<>
    struct NodeDomainTraits<MaterialDomain> {
        static constexpr const char* NodeIdPrefix = "mat_";
    };

    template<typename Domain>
    class NodeRegistry : public IGraphNodeRegistry {
    public:
        static NodeRegistry& Get();

        void Register(const GraphNodeDefinition& def, NodeFactory factory) {
            m_Definitions.push_back(def);
            m_DefMap[def.TypeName] = def;
            m_Factories[def.TypeName] = std::move(factory);
        }

        Ref<Engivix::UI::GraphNode> CreateNode(const std::string& typeName) override {
            auto it = m_Factories.find(typeName);
            return it != m_Factories.end() ? it->second() : nullptr;
        }

        const GraphNodeDefinition* FindDefinition(const std::string& typeName) const override {
            auto it = m_DefMap.find(typeName);
            return it != m_DefMap.end() ? &it->second : nullptr;
        }

        const std::vector<GraphNodeDefinition>& GetDefinitions() const override { return m_Definitions; }

    private:
        NodeRegistry();
        std::vector<GraphNodeDefinition> m_Definitions;
        std::unordered_map<std::string, GraphNodeDefinition> m_DefMap;
        std::unordered_map<std::string, NodeFactory> m_Factories;
    };

#ifndef Engine_EXPORTS
    extern template class ENGIVIX_API NodeRegistry<BlueprintDomain>;
    extern template class ENGIVIX_API NodeRegistry<MaterialDomain>;
#endif

}

