#pragma once
#include <vector>
#include <functional>
#include <mutex>

namespace Engivix {

    class MessageQueue {
    public:
        MessageQueue() = default;
        ~MessageQueue() {
            Flush();
        }

        static MessageQueue& Get() {
            static MessageQueue instance;
            return instance;
        }

        // Enqueue a deferred task thread-safely
        void Push(std::function<void()> task) {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Tasks.push_back(task);
        }

        // Flush and execute all pending tasks f the main thread
        void Flush() {
            std::vector<std::function<void()>> tasksToRun;
            {
                std::lock_guard<std::mutex> lock(m_Mutex);
                if (m_Tasks.empty()) return;
                tasksToRun = std::move(m_Tasks);
                m_Tasks.clear();
            }

            for (const auto& task : tasksToRun) {
                if (task) {
                    task();
                }
            }
        }

        size_t GetPendingCount() {
            std::lock_guard<std::mutex> lock(m_Mutex);
            return m_Tasks.size();
        }

    private:
        std::vector<std::function<void()>> m_Tasks;
        std::mutex m_Mutex;
    };

} // namespace Engivix
