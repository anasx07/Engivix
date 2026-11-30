#include "Engivix/Core/UUID.h"
#include <random>

namespace Engivix {
    static thread_local std::random_device s_RandomDevice;
    static thread_local std::mt19937_64 s_Engine(s_RandomDevice());
    static thread_local std::uniform_int_distribution<uint64_t> s_UniformDistribution;

    UUID::UUID() {
        do {
            m_UUID = s_UniformDistribution(s_Engine);
        } while (m_UUID == 0);
    }
    UUID::UUID(uint64_t uuid) : m_UUID(uuid) {}
}