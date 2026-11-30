#pragma once
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Types/GraphTypes.h"
#include <string>
#include <memory>
#include <nlohmann/json.hpp>

namespace Engivix::UI {

struct GraphPin;

struct GraphLink : public RefCounted {
    GraphLink() = default;
    GraphLink(std::string_view linkId, GraphPin* start, GraphPin* end)
        : id(linkId), startPin(start), endPin(end) {}

    Ref<GraphLink> shared_from_this() { return Ref<GraphLink>(this); }
    std::string id;
    
    // Connections
    GraphPin* startPin = nullptr; // Output
    GraphPin* endPin = nullptr;   // Input
    
    // Visual helpers
    glm::vec4 color = {1.0f, 1.0f, 1.0f, 1.0f};
    [[nodiscard]] constexpr bool isValid() const noexcept {
        return startPin && endPin && startPin != endPin;
    }

    [[nodiscard]] PinType getPinType() const noexcept;

    nlohmann::json toJson() const;
};

} // namespace Engivix::UI
