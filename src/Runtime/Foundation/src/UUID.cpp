#include "Engivix/Core/UUID.h"
#include <random>

namespace Engivix {
    static thread_local std::mt19937_64 s_Engine = []() {
        std::random_device rd;
        std::seed_seq seq{ rd(), rd(), rd(), rd() };
        return std::mt19937_64(seq);
    }();
    static thread_local std::uniform_int_distribution<uint64_t> s_UniformDistribution;

    UUID::UUID() {
        do {
            m_UUID = s_UniformDistribution(s_Engine);
        } while (m_UUID == 0);
    }
    UUID::UUID(uint64_t uuid) : m_UUID(uuid) {}
}