#pragma once
#include "Engivix/Core.h"
#include "Engivix/UI/IGUI.h"
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>

namespace Engivix {

    enum class UIError : uint8_t {
        EmptyInput = 0,
        ParseError,
        InvalidSchema,
        MaxDepthExceeded
    };

    class ENGIVIX_API IGUISerializer {
    public:
        [[nodiscard]] static std::string Serialize(const Ref<IGUIWidget>& root);
        [[nodiscard]] static std::expected<Ref<IGUIWidget>, UIError> TryDeserialize(std::string_view jsonStr);
        static Ref<IGUIWidget> Deserialize(const std::string& jsonStr);
    };

}
