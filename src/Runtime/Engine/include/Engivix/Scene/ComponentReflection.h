#pragma once

// Engivix component reflection system.
// Uses template-metaprogramming field descriptors instead of stringly-typed macros.
// Supports: scalars, enums, glm::vec2/3/4, AssetHandle, std::vector<T>.
// Adding a new component = one struct definition + one ENG_COMPONENT(...) call.
// No need to touch serialization code or editor dispatch.

#include "Engivix/Reflect/Reflect.h"

// Component registration macro.
// Usage inside a component struct:
//   ENG_COMPONENT(MyComponent, 1,
//       Reflect::MakeField("FieldName", &MyComponent::FieldName),
//       ...
//   )
#define ENG_COMPONENT(Type, Version, ...)                                                          \
    static constexpr const char* GetTypeName() { return #Type; }                                    \
    static constexpr uint32_t GetVersion() { return Version; }                                       \
    static constexpr auto GetFields() { return std::make_tuple(__VA_ARGS__); }

#define ENG_FIELD(Type, Field, ...) Reflect::MakeField(#Field, &Type::Field)
