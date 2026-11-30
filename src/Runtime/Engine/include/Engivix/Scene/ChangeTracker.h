#pragma once
#include <cstdint>

namespace Engivix {

    template<typename T>
    class ChangeTracker {
    public:
        ChangeTracker() : m_Value(T()), m_DirtyTick(1), m_LastCheckedTick(0) {}
        explicit ChangeTracker(const T& value) : m_Value(value), m_DirtyTick(1), m_LastCheckedTick(0) {}

        const T& Get() const {
            return m_Value;
        }

        // Returns a mutable reference and automatically marks the field as dirty!
        T& Mutate(uint32_t currentTick) {
            m_DirtyTick = currentTick;
            return m_Value;
        }

        void Set(const T& value, uint32_t currentTick) {
            m_Value = value;
            m_DirtyTick = currentTick;
        }

        // Checks if the field has changed since our last check tick
        bool IsChanged(uint32_t lastCheckedTick) const {
            return m_DirtyTick > lastCheckedTick;
        }

        uint32_t GetDirtyTick() const { return m_DirtyTick; }

    private:
        T m_Value;
        uint32_t m_DirtyTick = 0;
        uint32_t m_LastCheckedTick = 0;
    };

} // namespace Engivix
