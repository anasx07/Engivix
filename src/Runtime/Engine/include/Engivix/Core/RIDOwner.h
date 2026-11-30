#pragma once
#include "Engivix/Core/RID.h"
#include <unordered_map>
#include <mutex>
#include <memory>

namespace Engivix {

    template<typename T>
    class RIDOwner {
    public:
        RIDOwner() = default;
        ~RIDOwner() {
            Clear();
        }

        RID Allocate(std::shared_ptr<T> resource) {
            std::lock_guard<std::mutex> lock(m_Mutex);
            uint64_t id = ++m_Counter;
            RID rid(id);
            m_Resources[id] = resource;
            return rid;
        }

        std::shared_ptr<T> Get(RID rid) {
            if (!rid.IsValid()) return nullptr;
            std::lock_guard<std::mutex> lock(m_Mutex);
            auto it = m_Resources.find(rid.ID);
            return (it != m_Resources.end()) ? it->second : nullptr;
        }

        void Free(RID rid) {
            if (!rid.IsValid()) return;
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Resources.erase(rid.ID);
        }

        void Clear() {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Resources.clear();
        }

    private:
        std::unordered_map<uint64_t, std::shared_ptr<T>> m_Resources;
        uint64_t m_Counter = 0;
        std::mutex m_Mutex;
    };

} // namespace Engivix
