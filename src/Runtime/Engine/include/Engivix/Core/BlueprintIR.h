#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/BlueprintRuntime.h"
#include "Engivix/Core/BlueprintCallStack.h"
#include <vector>
#include <string>
#include <unordered_map>
#include <memory>
#include <variant>

namespace Engivix {

    static constexpr uint32_t kInvalidIRIndex = 0xFFFFFFFF;
    static constexpr uint16_t kInvalidIRPinIndex = 0xFFFF;
    static constexpr uint16_t kInvalidIRVarSlot = 0xFFFF;

    struct IRLink {
        uint32_t TargetNodeIdx = kInvalidIRIndex;
        uint16_t TargetPinIdx  = kInvalidIRPinIndex;

        bool IsValid() const { return TargetNodeIdx != kInvalidIRIndex; }
    };

    struct IRPin {
        uint16_t PinIdx = 0;
        std::string Name;
        std::string Type;
        RuntimePinDirection Direction = RuntimePinDirection::Input;
        bool IsSplit = false;
        bool IsSubPin = false;
        uint16_t ParentPinIdx = kInvalidIRPinIndex;

        // Pre-parsed literal index in CompiledBlueprintIR::Literals (kInvalidIRIndex if none)
        uint32_t LiteralIdx = kInvalidIRIndex;

        // Fast variable slot index in InstanceVarSlots (kInvalidIRVarSlot if none)
        uint16_t VarSlotIdx = kInvalidIRVarSlot;

        // Primary execution or data target link
        IRLink PrimaryLink;

        // Secondary / fan-out links (e.g. Pure output feeding multiple inputs)
        std::vector<IRLink> AdditionalLinks;

        bool HasLink() const { return PrimaryLink.IsValid(); }
        size_t TotalLinks() const {
            if (!PrimaryLink.IsValid()) return 0;
            return 1 + AdditionalLinks.size();
        }
    };

    struct alignas(32) IRNode {
        uint32_t NodeIdx = 0;
        std::string OriginalNodeId;   // For debugging and breakpoints
        std::string OriginalNodeType; // Runtime node type identifier (e.g. "event_tick")
        std::string Title;
        ENodeType NodeType = ENodeType::Unknown;
        bool IsPure = false;
        bool HasBreakpoint = false;

        // Pin slices into CompiledBlueprintIR::InputPins / OutputPins
        uint32_t InputPinOffset = 0;
        uint16_t InputPinCount = 0;
        uint32_t OutputPinOffset = 0;
        uint16_t OutputPinCount = 0;

        // Node-level metadata
        uint16_t VarSlotIdx = kInvalidIRVarSlot;
        std::string CustomIdentifier; // FunctionName, DispatcherName, TagName, etc.
    };

    class ENGIVIX_API CompiledBlueprintIR {
    public:
        CompiledBlueprintIR() = default;

        // Flat contiguous memory buffers
        std::vector<IRNode> Nodes;
        std::vector<IRPin> InputPins;
        std::vector<IRPin> OutputPins;

        // Pre-parsed literal pool
        std::vector<BPVariant> Literals;

        // O(1) Event Entry Jump Table
        std::unordered_map<std::string, uint32_t> EventEntryTable;

        // Dense variable mapping: Name or UUID string -> uint16_t slot index
        std::unordered_map<std::string, uint16_t> VariableSlots;
        std::vector<std::string> VariableSlotNames;
        std::vector<BPVariant> DefaultVariableValues;

        // Per-function local variable slot mappings & defaults
        struct FunctionMetadata {
            std::string Name;
            std::unordered_map<std::string, uint16_t> LocalVarSlots;
            std::vector<std::string> LocalVarSlotNames;
            std::vector<BPVariant> DefaultLocalValues;
            std::vector<std::string> InputParamNames;
            std::vector<std::string> OutputParamNames;
        };
        std::unordered_map<std::string, FunctionMetadata> Functions;

        // Fast Node & Pin Accessors (Zero hashing)
        const IRNode* GetNode(uint32_t nodeIdx) const {
            if (nodeIdx < Nodes.size()) return &Nodes[nodeIdx];
            return nullptr;
        }

        const IRPin* GetInputPin(const IRNode* node, uint16_t pinIdx) const {
            if (!node || pinIdx >= node->InputPinCount) return nullptr;
            uint32_t globalIdx = node->InputPinOffset + pinIdx;
            if (globalIdx < InputPins.size()) return &InputPins[globalIdx];
            return nullptr;
        }

        const IRPin* GetOutputPin(const IRNode* node, uint16_t pinIdx) const {
            if (!node || pinIdx >= node->OutputPinCount) return nullptr;
            uint32_t globalIdx = node->OutputPinOffset + pinIdx;
            if (globalIdx < OutputPins.size()) return &OutputPins[globalIdx];
            return nullptr;
        }

        const IRPin* FindInputPin(const IRNode* node, const std::string& pinName) const {
            if (!node) return nullptr;
            for (uint16_t i = 0; i < node->InputPinCount; ++i) {
                const auto* pin = GetInputPin(node, i);
                if (pin && pin->Name == pinName) return pin;
            }
            return nullptr;
        }

        const IRPin* FindOutputPin(const IRNode* node, const std::string& pinName) const {
            if (!node) return nullptr;
            for (uint16_t i = 0; i < node->OutputPinCount; ++i) {
                const auto* pin = GetOutputPin(node, i);
                if (pin && pin->Name == pinName) return pin;
            }
            return nullptr;
        }

        uint32_t FindEventEntry(const std::string& eventType) const {
            auto it = EventEntryTable.find(eventType);
            if (it != EventEntryTable.end()) return it->second;
            return kInvalidIRIndex;
        }

        uint16_t FindVariableSlot(const std::string& varNameOrId) const {
            auto it = VariableSlots.find(varNameOrId);
            if (it != VariableSlots.end()) return it->second;
            return kInvalidIRVarSlot;
        }

        const BPVariant* GetLiteral(uint32_t literalIdx) const {
            if (literalIdx < Literals.size()) return &Literals[literalIdx];
            return nullptr;
        }

        size_t GetMemoryFootprint() const {
            return sizeof(CompiledBlueprintIR) +
                   Nodes.capacity() * sizeof(IRNode) +
                   InputPins.capacity() * sizeof(IRPin) +
                   OutputPins.capacity() * sizeof(IRPin) +
                   Literals.capacity() * sizeof(BPVariant) +
                   DefaultVariableValues.capacity() * sizeof(BPVariant);
        }
    };

    class BlueprintGeneratedClass;
    struct BlueprintVariable;
    struct BlueprintFunction;

    class ENGIVIX_API BlueprintIRBuilder {
    public:
        // Builds flat CompiledBlueprintIR from a serialized RuntimeGraph inside Engine runtime
        static std::shared_ptr<CompiledBlueprintIR> BuildFromRuntimeGraph(
            const RuntimeGraph* runtimeGraph
        );
        static std::shared_ptr<CompiledBlueprintIR> BuildFromRuntimeGraph(
            const RuntimeGraph* runtimeGraph,
            const std::vector<BlueprintVariable>& variables
        );
        static std::shared_ptr<CompiledBlueprintIR> BuildFromRuntimeGraph(
            const RuntimeGraph* runtimeGraph,
            const std::vector<BlueprintVariable>& variables,
            const std::vector<BlueprintFunction>& functions
        );

        // Returns existing CompiledIR or builds and caches it on genClass if MainGraph exists
        static std::shared_ptr<CompiledBlueprintIR> EnsureCompiledIR(
            const std::shared_ptr<BlueprintGeneratedClass>& genClass
        );
        static std::shared_ptr<CompiledBlueprintIR> EnsureCompiledIR(
            const std::shared_ptr<BlueprintGeneratedClass>& genClass,
            const std::vector<BlueprintVariable>& variables
        );
        static std::shared_ptr<CompiledBlueprintIR> EnsureCompiledIR(
            const std::shared_ptr<BlueprintGeneratedClass>& genClass,
            const std::vector<BlueprintVariable>& variables,
            const std::vector<BlueprintFunction>& functions
        );
    };

}
