#pragma once
#include <cstdint>

namespace Engivix {

    struct RID {
        uint64_t ID = 0;

        RID() = default;
        explicit RID(uint64_t id) : ID(id) {}

        bool IsValid() const { return ID != 0; }
        explicit operator bool() const { return IsValid(); }

        bool operator==(const RID& other) const { return ID == other.ID; }
        bool operator!=(const RID& other) const { return ID != other.ID; }
        bool operator<(const RID& other) const { return ID < other.ID; }
    };

} // namespace Engivix
