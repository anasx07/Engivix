#pragma once

namespace Engivix::UI {

/**
 * @brief Direction of a graph pin (Input or Output)
 */
enum class PinDirection {
    Input,
    Output
};

/**
 * @brief Type of data a pin can carry
 */
enum class PinType {
    Execution,
    Boolean,
    Integer,
    Float,
    String,
    Vector2,
    Vector3,
    Vector4,
    Color,
    Object,
    Struct,
    Enum,
    Array,
    Map,
    SoftObjectReference,
    Wildcard,
    Byte,
    Double,
    Name,
    Text,
    Rotator,
    Transform,
    Delegate
};

/**
 * @brief Container type for a pin
 */
enum class PinContainerType {
    None,
    Array,
    Map
};

} // namespace Engivix::UI
