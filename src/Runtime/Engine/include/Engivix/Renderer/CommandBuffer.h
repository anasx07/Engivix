#pragma once
#include "Engivix/Renderer/DrawList.h"
#include <vector>
#include <mutex>

namespace Engivix {

    class CommandBuffer {
    public:
        CommandBuffer() = default;

        void SubmitDrawList(const DrawList& list) {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_DrawLists.push_back(list);
        }

        void SubmitDrawList(DrawList&& list) {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_DrawLists.push_back(std::move(list));
        }

        const std::vector<DrawList>& GetDrawLists() const { return m_DrawLists; }

        void Clear() {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_DrawLists.clear();
        }

    private:
        std::vector<DrawList> m_DrawLists;
        std::mutex m_Mutex;
    };

} // namespace Engivix
