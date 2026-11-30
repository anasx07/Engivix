#pragma once
#include <string>
#include <unordered_map>
#include <memory>
#include <vector>
#include <variant>
#include <glm/glm.hpp>
#include "Engivix/Scene/Entity.h"

#include "Engivix/Core/BlueprintRuntime.h"
#include "Engivix/Core/KeyCodes.h"
#include <Engivix/Core/Variant.h>

namespace Engivix {

    struct EntityHasher {
        size_t operator()(const Entity& e) const noexcept {
            return std::hash<uint32_t>{}(static_cast<uint32_t>(e.GetHandle())) ^
                   (std::hash<const void*>{}(static_cast<const void*>(e.GetRawScene())) << 1);
        }
    };

    struct BPArray;

    struct ENGIVIX_API BPDelegate {
        Entity TargetEntity;
        std::string EventName;
        uint64_t SourceFiberId = 0;

        BPDelegate() = default;
        BPDelegate(Entity target, std::string eventName, uint64_t sourceFiberId = 0)
            : TargetEntity(target), EventName(std::move(eventName)), SourceFiberId(sourceFiberId) {}

        bool operator==(const BPDelegate& other) const {
            bool fiberMatch = (SourceFiberId == 0 || other.SourceFiberId == 0 || SourceFiberId == other.SourceFiberId);
            return TargetEntity == other.TargetEntity && EventName == other.EventName && fiberMatch;
        }
    };

    using BPVariant = std::variant<
        float, 
        int, 
        bool, 
        std::string, 
        glm::vec2,
        glm::vec3, 
        glm::vec4, 
        Entity, 
        std::shared_ptr<BPArray>, 
        std::shared_ptr<void>,
        BPDelegate
    >;

    inline BPVariant ToBPVariant(const Variant& v) {
        switch (v.VarType) {
            case Variant::Type::Bool: return v.Value.AsBool;
            case Variant::Type::Int: return v.Value.AsInt;
            case Variant::Type::Float: return v.Value.AsFloat;
            case Variant::Type::Double: return static_cast<float>(v.Value.AsDouble);
            case Variant::Type::String: return v.StringValue;
            case Variant::Type::Vec2: return v.Value.AsVec2;
            case Variant::Type::Vec3: return v.Value.AsVec3;
            case Variant::Type::Vec4: return v.Value.AsVec4;
            default: return 0.0f;
        }
    }

    inline Variant ToVariant(const BPVariant& bpv) {
        if (std::holds_alternative<float>(bpv)) return Variant(std::get<float>(bpv));
        if (std::holds_alternative<int>(bpv)) return Variant(std::get<int>(bpv));
        if (std::holds_alternative<bool>(bpv)) return Variant(std::get<bool>(bpv));
        if (std::holds_alternative<std::string>(bpv)) return Variant(std::get<std::string>(bpv));
        if (std::holds_alternative<glm::vec2>(bpv)) return Variant(std::get<glm::vec2>(bpv));
        if (std::holds_alternative<glm::vec3>(bpv)) return Variant(std::get<glm::vec3>(bpv));
        if (std::holds_alternative<glm::vec4>(bpv)) return Variant(std::get<glm::vec4>(bpv));
        if (std::holds_alternative<Entity>(bpv)) {
            auto e = std::get<Entity>(bpv);
            return Variant(static_cast<uint64_t>(e.GetHandle()));
        }
        if (std::holds_alternative<std::shared_ptr<void>>(bpv)) {
            return Variant(std::get<std::shared_ptr<void>>(bpv).get());
        }
        return Variant();
    }

    struct BPArray {
        std::vector<BPVariant> elements;
    };

    ENGIVIX_API float BPVariantToFloat(const BPVariant& v);
    ENGIVIX_API int BPVariantToInt(const BPVariant& v);
    ENGIVIX_API bool BPVariantToBool(const BPVariant& v);
    ENGIVIX_API std::string BPVariantToDisplayString(const BPVariant& v);
    ENGIVIX_API glm::vec2 BPVariantToVec2(const BPVariant& v);
    ENGIVIX_API glm::vec3 BPVariantToVec3(const BPVariant& v);
    ENGIVIX_API bool BPVariantEquals(const BPVariant& a, const BPVariant& b);
    ENGIVIX_API KeyCode BPStringToKeyCode(const std::string& name);

    enum class LoopType {
        For,
        While,
        ForEach
    };

    struct LoopFrame {
        LoopType Type;
        const RuntimeNode* LoopNode = nullptr;
        int CallStackDepth = 0;

        // For loop tracking
        int CurrentIndex = 0;
        int LastIndex = 0;

        // ForEach loop tracking
        std::shared_ptr<BPArray> Array;
        size_t ArraySize = 0;
    };

    struct SequenceBranch {
        const RuntimeNode* Node = nullptr;
        const RuntimePin* EntryPin = nullptr;
        int CallStackDepth = 0;
        int LoopStackDepth = 0;
    };

    struct CallFrame {
        std::string FunctionName;
        std::unordered_map<std::string, BPVariant> LocalVars;
        std::unordered_map<std::string, BPVariant> NodeReturnValues;
        std::shared_ptr<RuntimeGraph> Graph;
        const RuntimeNode* ReturnNode = nullptr;
    };

}

