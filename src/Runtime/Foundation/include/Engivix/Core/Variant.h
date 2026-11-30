#pragma once

#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <type_traits>
#include <glm/glm.hpp>

namespace Engivix {

    struct Variant {
        enum class Type : uint8_t {
            Nil = 0,
            Bool,
            Int,
            Float,
            Double,
            Pointer,
            String,
            Vec2,
            Vec3,
            Vec4,
            UInt64
        };

        Type VarType = Type::Nil;

        union {
            bool AsBool;
            int AsInt;
            float AsFloat;
            double AsDouble;
            void* AsPointer;
            const char* AsString;
            glm::vec2 AsVec2;
            glm::vec3 AsVec3;
            glm::vec4 AsVec4;
            uint64_t AsUInt64;
        } Value;

        std::string StringValue;

        Variant() : VarType(Type::Nil) { std::memset(&Value, 0, sizeof(Value)); }

        Variant(const Variant& other) : VarType(other.VarType), Value(other.Value), StringValue(other.StringValue) {
            if (VarType == Type::String) {
                Value.AsString = StringValue.c_str();
            }
        }

        Variant(Variant&& other) noexcept : VarType(other.VarType), Value(other.Value), StringValue(std::move(other.StringValue)) {
            if (VarType == Type::String) {
                Value.AsString = StringValue.c_str();
            }
            other.VarType = Type::Nil;
            std::memset(&other.Value, 0, sizeof(other.Value));
        }

        Variant& operator=(const Variant& other) {
            if (this != &other) {
                VarType = other.VarType;
                Value = other.Value;
                StringValue = other.StringValue;
                if (VarType == Type::String) {
                    Value.AsString = StringValue.c_str();
                }
            }
            return *this;
        }

        Variant& operator=(Variant&& other) noexcept {
            if (this != &other) {
                VarType = other.VarType;
                Value = other.Value;
                StringValue = std::move(other.StringValue);
                if (VarType == Type::String) {
                    Value.AsString = StringValue.c_str();
                }
                other.VarType = Type::Nil;
                std::memset(&other.Value, 0, sizeof(other.Value));
            }
            return *this;
        }

        Variant(bool val) : VarType(Type::Bool) { std::memset(&Value, 0, sizeof(Value)); Value.AsBool = val; }
        Variant(int val) : VarType(Type::Int) { std::memset(&Value, 0, sizeof(Value)); Value.AsInt = val; }
        Variant(uint32_t val) : VarType(Type::UInt64) { std::memset(&Value, 0, sizeof(Value)); Value.AsUInt64 = val; }
        Variant(uint64_t val) : VarType(Type::UInt64) { std::memset(&Value, 0, sizeof(Value)); Value.AsUInt64 = val; }
        Variant(float val) : VarType(Type::Float) { std::memset(&Value, 0, sizeof(Value)); Value.AsFloat = val; }
        Variant(double val) : VarType(Type::Double) { std::memset(&Value, 0, sizeof(Value)); Value.AsDouble = val; }
        Variant(void* val) : VarType(Type::Pointer) { std::memset(&Value, 0, sizeof(Value)); Value.AsPointer = val; }
        Variant(const char* val) : VarType(Type::String) {
            std::memset(&Value, 0, sizeof(Value));
            if (val) {
                StringValue = val;
            }
            Value.AsString = StringValue.c_str();
        }
        Variant(const std::string& val) : VarType(Type::String), StringValue(val) {
            std::memset(&Value, 0, sizeof(Value));
            Value.AsString = StringValue.c_str();
        }
        Variant(std::string&& val) : VarType(Type::String), StringValue(std::move(val)) {
            std::memset(&Value, 0, sizeof(Value));
            Value.AsString = StringValue.c_str();
        }
        Variant(const glm::vec2& val) : VarType(Type::Vec2) { std::memset(&Value, 0, sizeof(Value)); Value.AsVec2 = val; }
        Variant(const glm::vec3& val) : VarType(Type::Vec3) { std::memset(&Value, 0, sizeof(Value)); Value.AsVec3 = val; }
        Variant(const glm::vec4& val) : VarType(Type::Vec4) { std::memset(&Value, 0, sizeof(Value)); Value.AsVec4 = val; }

        bool IsNil() const { return VarType == Type::Nil; }
        bool IsValid() const { return VarType != Type::Nil; }
        Type GetType() const { return VarType; }

        bool operator==(const Variant& other) const {
            if (VarType != other.VarType) return false;
            switch (VarType) {
                case Type::Nil: return true;
                case Type::Bool: return Value.AsBool == other.Value.AsBool;
                case Type::Int: return Value.AsInt == other.Value.AsInt;
                case Type::UInt64: return Value.AsUInt64 == other.Value.AsUInt64;
                case Type::Float: return Value.AsFloat == other.Value.AsFloat;
                case Type::Double: return Value.AsDouble == other.Value.AsDouble;
                case Type::Pointer: return Value.AsPointer == other.Value.AsPointer;
                case Type::String: return StringValue == other.StringValue;
                case Type::Vec2: return Value.AsVec2 == other.Value.AsVec2;
                case Type::Vec3: return Value.AsVec3 == other.Value.AsVec3;
                case Type::Vec4: return Value.AsVec4 == other.Value.AsVec4;
            }
            return false;
        }

        bool operator!=(const Variant& other) const {
            return !(*this == other);
        }
    };

    // Helper for runtime any_cast with flexible conversions
    template<typename TargetType>
    TargetType ConvertVariant(const Variant& val) {
        if constexpr (std::is_same_v<TargetType, bool>) {
            if (val.VarType == Variant::Type::Bool) return val.Value.AsBool;
            if (val.VarType == Variant::Type::Int) return val.Value.AsInt != 0;
            if (val.VarType == Variant::Type::UInt64) return val.Value.AsUInt64 != 0;
            if (val.VarType == Variant::Type::Float) return val.Value.AsFloat != 0.0f;
            if (val.VarType == Variant::Type::Double) return val.Value.AsDouble != 0.0;
        }
        if constexpr (std::is_same_v<TargetType, int>) {
            if (val.VarType == Variant::Type::Int) return val.Value.AsInt;
            if (val.VarType == Variant::Type::UInt64) return static_cast<int>(val.Value.AsUInt64);
            if (val.VarType == Variant::Type::Float) return static_cast<int>(val.Value.AsFloat);
            if (val.VarType == Variant::Type::Double) return static_cast<int>(val.Value.AsDouble);
            if (val.VarType == Variant::Type::Bool) return val.Value.AsBool ? 1 : 0;
        }
        if constexpr (std::is_same_v<TargetType, uint32_t>) {
            if (val.VarType == Variant::Type::UInt64) return static_cast<uint32_t>(val.Value.AsUInt64);
            if (val.VarType == Variant::Type::Int) return static_cast<uint32_t>(val.Value.AsInt);
            if (val.VarType == Variant::Type::Float) return static_cast<uint32_t>(val.Value.AsFloat);
            if (val.VarType == Variant::Type::Double) return static_cast<uint32_t>(val.Value.AsDouble);
            if (val.VarType == Variant::Type::Bool) return val.Value.AsBool ? 1u : 0u;
        }
        if constexpr (std::is_same_v<TargetType, uint64_t>) {
            if (val.VarType == Variant::Type::UInt64) return val.Value.AsUInt64;
            if (val.VarType == Variant::Type::Int) return static_cast<uint64_t>(val.Value.AsInt);
            if (val.VarType == Variant::Type::Float) return static_cast<uint64_t>(val.Value.AsFloat);
            if (val.VarType == Variant::Type::Double) return static_cast<uint64_t>(val.Value.AsDouble);
            if (val.VarType == Variant::Type::Bool) return val.Value.AsBool ? 1ull : 0ull;
        }
        if constexpr (std::is_same_v<TargetType, float>) {
            if (val.VarType == Variant::Type::Float) return val.Value.AsFloat;
            if (val.VarType == Variant::Type::Double) return static_cast<float>(val.Value.AsDouble);
            if (val.VarType == Variant::Type::Int) return static_cast<float>(val.Value.AsInt);
            if (val.VarType == Variant::Type::UInt64) return static_cast<float>(val.Value.AsUInt64);
        }
        if constexpr (std::is_same_v<TargetType, double>) {
            if (val.VarType == Variant::Type::Double) return val.Value.AsDouble;
            if (val.VarType == Variant::Type::Float) return static_cast<double>(val.Value.AsFloat);
            if (val.VarType == Variant::Type::Int) return static_cast<double>(val.Value.AsInt);
            if (val.VarType == Variant::Type::UInt64) return static_cast<double>(val.Value.AsUInt64);
        }
        if constexpr (std::is_same_v<TargetType, std::string>) {
            if (val.VarType == Variant::Type::String) return val.StringValue;
        }
        if constexpr (std::is_same_v<TargetType, const char*>) {
            if (val.VarType == Variant::Type::String) return val.Value.AsString ? val.Value.AsString : val.StringValue.c_str();
        }
        if constexpr (std::is_same_v<TargetType, void*>) {
            if (val.VarType == Variant::Type::Pointer) return val.Value.AsPointer;
        }
        if constexpr (std::is_same_v<TargetType, glm::vec2>) {
            if (val.VarType == Variant::Type::Vec2) return val.Value.AsVec2;
        }
        if constexpr (std::is_same_v<TargetType, glm::vec3>) {
            if (val.VarType == Variant::Type::Vec3) return val.Value.AsVec3;
        }
        if constexpr (std::is_same_v<TargetType, glm::vec4>) {
            if (val.VarType == Variant::Type::Vec4) return val.Value.AsVec4;
        }
        
        throw std::runtime_error("Incompatible Variant conversion");
    }

} // namespace Engivix
