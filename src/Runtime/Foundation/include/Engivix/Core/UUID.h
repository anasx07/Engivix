#pragma once
#include "Engivix/Core.h"
#include <cstdint>

namespace Engivix {
    class ENG_FOUNDATION_API UUID {
    public:
        UUID();
        UUID(uint64_t uuid);
        UUID(const UUID&) = default;

        operator uint64_t() const { return m_UUID; }
    private:
        uint64_t m_UUID;
    };

    using AssetHandle = UUID;
}

namespace std {
    template <typename T> struct hash;
    template<>
    struct hash<Engivix::UUID> {
        std::size_t operator()(const Engivix::UUID& uuid) const {
            return (uint64_t)uuid;
        }
    };
}