#pragma once
#include <nlohmann/json.hpp>
#include <cstdint>
#include <vector>
#include <string>
#include <type_traits>
#include <tuple>
#include <algorithm>
#include <string_view>
#include <glm/glm.hpp>
#include <filesystem>
#include "Engivix/Core/UUID.h"
#include "Engivix/Core/Archive.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/VFS.h"

namespace Engivix {
    inline AssetHandle ParseAssetHandleOrUUID(const nlohmann::json& elem) {
        if (elem.is_number_unsigned() || elem.is_number_integer()) {
            return AssetHandle(elem.get<uint64_t>());
        }
        if (elem.is_number_float()) {
            return AssetHandle(static_cast<uint64_t>(elem.get<double>()));
        }
        if (elem.is_string()) {
            std::string str = elem.get<std::string>();
            if (str.empty() || str == "0" || str == "null") {
                return AssetHandle(0);
            }

            // 1. Try parsing purely as a numeric integer string (UUID / AssetHandle)
            try {
                size_t idx = 0;
                uint64_t num = std::stoull(str, &idx);
                if (idx == str.size()) {
                    return AssetHandle(num);
                }
            } catch (...) {}

            // 2. Query AssetRegistry for direct or canonical path
            AssetMetadata meta;
            if (AssetRegistry::GetAssetData(str, meta) && meta.Handle != 0) {
                return meta.Handle;
            }

            std::string canonical = AssetRegistry::CanonicalizePath(str);
            if (AssetRegistry::GetAssetData(canonical, meta) && meta.Handle != 0) {
                return meta.Handle;
            }

            // 3. Fallback: check if file physically exists on disk (directly or via VFS) and import it
            std::string vfsPath = VFS::Resolve(str);
            if (std::filesystem::exists(str) || (!vfsPath.empty() && std::filesystem::exists(vfsPath))) {
                AssetHandle imported = AssetManager::ImportAsset(str);
                if (imported != 0) {
                    return imported;
                }
            }
        }
        return AssetHandle(0);
    }

    inline void to_json(nlohmann::json& j, const UUID& uuid) {
        j = static_cast<uint64_t>(uuid);
    }

    inline void from_json(const nlohmann::json& j, UUID& uuid) {
        uuid = ParseAssetHandleOrUUID(j);
    }
}

// ── Reflection Metadata Markers (UHT style) ──
#define ENG_CLASS(...)
#define ENG_STRUCT(...)
#define ENG_INTERFACE(...)
#define ENG_PROPERTY(...)
#define ENG_FUNCTION(...)
#define GENERATED_BODY()

namespace Engivix::Reflect {

    // ── FNV-1a 64-bit Compile-time String Hashing (TypeID) ──
    constexpr uint64_t HashTypeName(std::string_view str) {
        uint64_t hash = 14695981039346656037ULL;
        for (char c : str) {
            hash ^= static_cast<uint64_t>(static_cast<unsigned char>(c));
            hash *= 1099511628211ULL;
        }
        return hash;
    }

    template<typename T>
    inline uint64_t GetTypeID() {
        return HashTypeName(typeid(T).name());
    }

    // ── Function Metadata (UHT style) ──
    struct FunctionMetadata {
        bool IsCallable = false;
        bool IsConsoleCommand = false;
        bool IsPure = false;
        const char* Category = "";
        const char* Description = "";
    };

    // ── Field descriptor with optional clamping metadata ──
    template<typename Owner, typename T>
    struct Field {
        using OwnerType = Owner;
        using ValueType = T;
        const char* Name;
        T Owner::* Member;

        // Constraints Metadata (UE5 style)
        float Min = -3.402823466e+38F; // FLT_MIN
        float Max = 3.402823466e+38F;  // FLT_MAX
        bool IsReadOnly = false;
        bool IsAdvanced = false;

        // Custom Deserializer callback for non-trivial types (UE5 style custom serializers)
        using FCustomDeserializer = void(*)(Owner&, const nlohmann::json&);
        FCustomDeserializer CustomDeserializer = nullptr;

        // Fluent constraint chaining builders
        constexpr Field Range(float minVal, float maxVal) const {
            Field copy = *this;
            copy.Min = minVal;
            copy.Max = maxVal;
            return copy;
        }

        constexpr Field ReadOnly(bool ro = true) const {
            Field copy = *this;
            copy.IsReadOnly = ro;
            return copy;
        }

        constexpr Field Advanced(bool adv = true) const {
            Field copy = *this;
            copy.IsAdvanced = adv;
            return copy;
        }

        constexpr Field SetCustomDeserializer(FCustomDeserializer cb) const {
            Field copy = *this;
            copy.CustomDeserializer = cb;
            return copy;
        }
    };

    // CTAD helper — avoids preprocessor comma issues inside macro __VA_ARGS__
    template<typename Owner, typename T>
    constexpr Field<Owner, T> MakeField(const char* name, T Owner::* member, bool isAdvanced = false) {
        Field<Owner, T> f{ name, member };
        f.IsAdvanced = isAdvanced;
        return f;
    }

    // ── WriteField: write a single field to JSON ──

    // Generic scalar (non-enum, non-vector)
    template<typename T, std::enable_if_t<!std::is_enum_v<T>, int> = 0>
    void WriteField(nlohmann::json& j, const char* name, const T& value) {
        j[name] = value;
    }

    inline void WriteField(nlohmann::json& j, const char* name, const std::string& value) {
        j[name] = value;
    }

    inline void WriteField(nlohmann::json& j, const char* name, const glm::vec2& value) {
        j[name] = { value.x, value.y };
    }
    inline void WriteField(nlohmann::json& j, const char* name, const glm::vec3& value) {
        j[name] = { value.x, value.y, value.z };
    }
    inline void WriteField(nlohmann::json& j, const char* name, const glm::vec4& value) {
        j[name] = { value.x, value.y, value.z, value.w };
    }

    inline void WriteField(nlohmann::json& j, const char* name, AssetHandle value) {
        j[name] = static_cast<uint64_t>(value);
    }

    // Enum
    template<typename T, std::enable_if_t<std::is_enum_v<T>, int> = 0>
    void WriteField(nlohmann::json& j, const char* name, T value) {
        j[name] = static_cast<int>(value);
    }

    // Vector
    template<typename T>
    void WriteField(nlohmann::json& j, const char* name, const std::vector<T>& value) {
        auto arr = nlohmann::json::array();
        for (const auto& v : value) arr.push_back(v);
        j[name] = arr;
    }

    // Vector of AssetHandle — needs explicit uint64_t cast
    inline void WriteField(nlohmann::json& j, const char* name, const std::vector<AssetHandle>& value) {
        auto arr = nlohmann::json::array();
        for (const auto& v : value) arr.push_back(static_cast<uint64_t>(v));
        j[name] = arr;
    }

    // ── ReadField: read a single field from JSON with clamping constraints ──

    // Generic scalar (non-enum, non-vector)
    template<typename Owner, typename T, std::enable_if_t<!std::is_enum_v<T>, int> = 0>
    void ReadField(const nlohmann::json& j, const Field<Owner, T>& field, T& value) {
        if (j.contains(field.Name)) {
            T rawVal = j[field.Name].get<T>();
            if constexpr (std::is_floating_point_v<T>) {
                value = std::clamp(rawVal, static_cast<T>(field.Min), static_cast<T>(field.Max));
            } else if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
                T minVal = field.Min > static_cast<float>(std::numeric_limits<T>::lowest())
                    ? static_cast<T>(field.Min)
                    : std::numeric_limits<T>::lowest();
                T maxVal = field.Max < static_cast<float>(std::numeric_limits<T>::max())
                    ? static_cast<T>(field.Max)
                    : std::numeric_limits<T>::max();
                if (minVal <= maxVal) {
                    value = std::clamp(rawVal, minVal, maxVal);
                } else {
                    value = rawVal;
                }
            } else {
                value = rawVal;
            }
        }
    }

    template<typename Owner>
    inline void ReadField(const nlohmann::json& j, const Field<Owner, glm::vec2>& field, glm::vec2& value) {
        if (j.contains(field.Name) && j[field.Name].is_array() && j[field.Name].size() >= 2) {
            auto& v = j[field.Name];
            float x = std::clamp(v[0].get<float>(), field.Min, field.Max);
            float y = std::clamp(v[1].get<float>(), field.Min, field.Max);
            value = { x, y };
        }
    }

    template<typename Owner>
    inline void ReadField(const nlohmann::json& j, const Field<Owner, glm::vec3>& field, glm::vec3& value) {
        if (j.contains(field.Name) && j[field.Name].is_array() && j[field.Name].size() >= 3) {
            auto& v = j[field.Name];
            float x = std::clamp(v[0].get<float>(), field.Min, field.Max);
            float y = std::clamp(v[1].get<float>(), field.Min, field.Max);
            float z = std::clamp(v[2].get<float>(), field.Min, field.Max);
            value = { x, y, z };
        }
    }

    template<typename Owner>
    inline void ReadField(const nlohmann::json& j, const Field<Owner, glm::vec4>& field, glm::vec4& value) {
        if (j.contains(field.Name) && j[field.Name].is_array() && j[field.Name].size() >= 4) {
            auto& v = j[field.Name];
            float x = std::clamp(v[0].get<float>(), field.Min, field.Max);
            float y = std::clamp(v[1].get<float>(), field.Min, field.Max);
            float z = std::clamp(v[2].get<float>(), field.Min, field.Max);
            float w = std::clamp(v[3].get<float>(), field.Min, field.Max);
            value = { x, y, z, w };
        }
    }

    template<typename Owner>
    inline void ReadField(const nlohmann::json& j, const Field<Owner, std::string>& field, std::string& value) {
        if (j.contains(field.Name)) value = j[field.Name].get<std::string>();
    }

    template<typename Owner>
    inline void ReadField(const nlohmann::json& j, const Field<Owner, AssetHandle>& field, AssetHandle& value) {
        if (j.contains(field.Name)) {
            value = ParseAssetHandleOrUUID(j[field.Name]);
        }
    }

    // Enum
    template<typename Owner, typename T, std::enable_if_t<std::is_enum_v<T>, int> = 0>
    void ReadField(const nlohmann::json& j, const Field<Owner, T>& field, T& value) {
        if (j.contains(field.Name)) value = static_cast<T>(j[field.Name].get<int>());
    }

    // Vector
    template<typename Owner, typename T>
    void ReadField(const nlohmann::json& j, const Field<Owner, std::vector<T>>& field, std::vector<T>& value) {
        if (j.contains(field.Name) && j[field.Name].is_array()) {
            value.clear(); value.reserve(j[field.Name].size());
            for (auto& elem : j[field.Name]) value.push_back(elem.get<T>());
        }
    }

    // Vector of AssetHandle — handles numbers and strings (paths/string UUIDs)
    template<typename Owner>
    inline void ReadField(const nlohmann::json& j, const Field<Owner, std::vector<AssetHandle>>& field, std::vector<AssetHandle>& value) {
        if (j.contains(field.Name) && j[field.Name].is_array()) {
            value.clear(); value.reserve(j[field.Name].size());
            for (auto& elem : j[field.Name]) {
                value.push_back(ParseAssetHandleOrUUID(elem));
            }
        }
    }

    // ── ForEachField: iterate component fields ──
    template<typename C, typename Func>
    inline void ForEachField(Func&& func) {
        auto fields = C::GetFields();
        using FieldsTuple = decltype(fields);
        constexpr size_t N = std::tuple_size_v<FieldsTuple>;
        [&]<size_t... Is>(std::index_sequence<Is...>) {
            (func(std::get<Is>(fields)), ...);
        }(std::make_index_sequence<N>{});
    }

    // ── SerializeToJson: write all fields of a component to JSON ──
    template<typename C>
    inline void SerializeToJson(const C& comp, nlohmann::json& j) {
        j = nlohmann::json::object();
        Reflect::ForEachField<C>([&](auto& field) {
            WriteField(j, field.Name, comp.*(field.Member));
        });
    }

    // ── DeserializeFromJson: read all fields of a component from JSON ──
    template<typename C>
    inline void DeserializeFromJson(C& comp, const nlohmann::json& j) {
        Reflect::ForEachField<C>([&](auto& field) {
            if (field.CustomDeserializer) {
                field.CustomDeserializer(comp, j);
            } else {
                ReadField(j, field, comp.*(field.Member));
            }
        });
    }

    // ── Archive Serialization ──
    template<typename Owner, typename T>
    inline void ArchiveField(IArchive& ar, const Field<Owner, T>& field, T& value) {
        if constexpr (std::is_enum_v<T>) {
            int32_t val = static_cast<int32_t>(value);
            ar.Serialize(field.Name, val);
            value = static_cast<T>(val);
        } else if constexpr (requires { value.Serialize(ar); }) {
            value.Serialize(ar);
        } else {
            ar.Serialize(field.Name, value);
        }
    }

    template<typename C>
    inline void SerializeToArchive(C& comp, IArchive& ar) {
        Reflect::ForEachField<C>([&](auto& field) {
            ArchiveField(ar, field, comp.*(field.Member));
        });
    }

} // namespace Engivix::Reflect

