#pragma once

#include "Engivix/Core/Service.h"
#include "Engivix/Core/Memory.h"
#include <functional>
#include <vector>
#include <queue>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <future>
#include <memory>
#include <string>
#include <chrono>
#include <unordered_set>
#include <unordered_map>

namespace Engivix {

    using TaskId = uint64_t;
    using TaskCounter = std::atomic<int32_t>;

    // Priority levels for tasks
    enum class TaskPriority {
        Low = 0,
        Normal = 1,
        High = 2
    };

    struct Task {
        std::function<void()> Work;
        std::function<void()> OnComplete; // runs on main thread after Work() completes
        TaskPriority Priority = TaskPriority::Normal;
        int64_t Order = 0; // FIFO within same priority
        TaskId Id = 0;
        std::shared_ptr<std::atomic<uint8_t>> State;
        TaskCounter* Counter = nullptr;
        bool IsFrameTask = false;

        bool operator<(const Task& other) const {
            if (Priority != other.Priority) return Priority < other.Priority;
            return Order > other.Order; // Lower order = earlier submission
        }
    };

    class ENG_VFS_API TaskScheduler {
    public:
        TaskScheduler() = default;

        static TaskScheduler& Get();

        // --- Lifecycle ---
        void Initialize(size_t workerCount = 0); // 0 = hardware concurrency - 1
        void Shutdown();
        bool IsRunning() const { return m_running.load(std::memory_order_acquire); }

        // --- Lock-Free Fast-Path Jobs & ParallelFor (Zero future/map allocations) ---
        // If counter != nullptr, it is incremented on dispatch and decremented when work completes.
        void Dispatch(std::function<void()> work,
                      TaskCounter* counter = nullptr,
                      TaskPriority priority = TaskPriority::Normal);

        // Forks [0, count) into batches of batchSize and waits cooperatively with work-stealing.
        void ParallelFor(uint32_t count,
                         uint32_t batchSize,
                         const std::function<void(uint32_t startIndex, uint32_t batchCount)>& work,
                         TaskPriority priority = TaskPriority::Normal);

        // Dispatches [0, count) batches asynchronously against an external TaskCounter.
        void DispatchParallelFor(uint32_t count,
                                 uint32_t batchSize,
                                 const std::function<void(uint32_t startIndex, uint32_t batchCount)>& work,
                                 TaskCounter& counter,
                                 TaskPriority priority = TaskPriority::Normal);

        // Cooperatively executes queued tasks (inline work-stealing) until counter <= targetValue.
        void WaitForCounter(TaskCounter& counter, int32_t targetValue = 0);

        // --- Enqueue ---
        // Enqueue async work. If callback provided, it's dispatched on main thread after.
        TaskId Enqueue(std::function<void()> work,
                       TaskPriority priority = TaskPriority::Normal,
                       std::function<void()> onComplete = nullptr,
                       std::vector<TaskId> dependencies = {});

        // Enqueue work that returns a value. Returns future for the result.
        // `dependencies`: list of TaskIds that must complete before this task starts.
        template<typename T>
        std::future<T> EnqueueWithResult(std::function<T()> work,
                                          TaskPriority priority = TaskPriority::Normal,
                                          std::vector<TaskId> dependencies = {}) {
            auto promise = std::make_shared<std::promise<T>>();
            auto promiseCompleted = std::make_shared<std::atomic<bool>>(false);
            auto future = promise->get_future();
            auto setBrokenPromise = [promise, promiseCompleted]() {
                bool expected = false;
                if (promiseCompleted->compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                    promise->set_exception(std::make_exception_ptr(std::future_error(std::future_errc::broken_promise)));
                }
            };
            TaskId id = Enqueue([promise, promiseCompleted, work = std::move(work)]() {
                try {
                    T value = work();
                    bool expected = false;
                    if (promiseCompleted->compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                        promise->set_value(std::move(value));
                    }
                } catch (...) {
                    bool expected = false;
                    if (promiseCompleted->compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                        promise->set_exception(std::current_exception());
                    }
                }
            }, priority, nullptr, std::move(dependencies));

            if (id != 0) {
                bool alreadyAborted = false;
                {
                    std::lock_guard<std::mutex> lock(m_queueMutex);
                    auto stateIt = m_taskStates.find(id);
                    if (stateIt != m_taskStates.end() && stateIt->second) {
                        uint8_t s = stateIt->second->load(std::memory_order_acquire) & 0x03;
                        if (s == 0) {
                            m_cancelCallbacks[id] = setBrokenPromise;
                        } else if (s == 3) {
                            alreadyAborted = true;
                        }
                    }
                }
                if (alreadyAborted) {
                    setBrokenPromise();
                }
            }
            return future;
        }

        // --- Enqueue Frame Tasks ---
        TaskId EnqueueFrameTask(std::function<void()> work,
                               TaskPriority priority = TaskPriority::Normal,
                               std::function<void()> onComplete = nullptr,
                               std::vector<TaskId> dependencies = {});

        template<typename T>
        std::future<T> EnqueueFrameTaskWithResult(std::function<T()> work,
                                                  TaskPriority priority = TaskPriority::Normal,
                                                  std::vector<TaskId> dependencies = {}) {
            auto promise = std::make_shared<std::promise<T>>();
            auto promiseCompleted = std::make_shared<std::atomic<bool>>(false);
            auto future = promise->get_future();
            auto setBrokenPromise = [promise, promiseCompleted]() {
                bool expected = false;
                if (promiseCompleted->compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                    promise->set_exception(std::make_exception_ptr(std::future_error(std::future_errc::broken_promise)));
                }
            };
            TaskId id = EnqueueFrameTask([promise, promiseCompleted, work = std::move(work)]() {
                try {
                    T value = work();
                    bool expected = false;
                    if (promiseCompleted->compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                        promise->set_value(std::move(value));
                    }
                } catch (...) {
                    bool expected = false;
                    if (promiseCompleted->compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                        promise->set_exception(std::current_exception());
                    }
                }
            }, priority, nullptr, std::move(dependencies));

            if (id != 0) {
                bool alreadyAborted = false;
                {
                    std::lock_guard<std::mutex> lock(m_queueMutex);
                    auto stateIt = m_taskStates.find(id);
                    if (stateIt != m_taskStates.end() && stateIt->second) {
                        uint8_t s = stateIt->second->load(std::memory_order_acquire) & 0x03;
                        if (s == 0) {
                            m_cancelCallbacks[id] = setBrokenPromise;
                        } else if (s == 3) {
                            alreadyAborted = true;
                        }
                    }
                }
                if (alreadyAborted) {
                    setBrokenPromise();
                }
            }
            return future;
        }

        // --- Worker Queue Flushing & Frame Task Synchronization ---
        void FlushWorkerQueues();
        void Flush() { FlushWorkerQueues(); }
        void WaitIdle() { FlushWorkerQueues(); }
        void WaitForFrameTasks();

        // --- Main thread dispatch ---
        // Called once per frame on the main thread to execute completed callbacks.
        void DispatchMainThread();

        // Run a task on the main thread next frame.
        void EnqueueMainThread(std::function<void()> work);

        // Cancel a pending task. Returns true if successfully cancelled before running.
        bool Cancel(TaskId id);

        // --- Synchronization Barrier (for Hot-Reload & Safe Module Swaps) ---
        void Pause();   // Pauses worker threads and waits until all active tasks complete
        void Resume();  // Resumes worker threads after pause
        bool IsPaused() const { return m_paused; }

        // --- Stats ---
        size_t GetQueuedTaskCount() const;
        size_t GetActiveWorkerCount() const { return m_workers.size(); }
        uint8_t GetTaskState(TaskId id) const;
        size_t GetActiveFrameTaskCount() const { return static_cast<size_t>(m_activeFrameTasks.load(std::memory_order_relaxed)); }
        size_t GetInFlightTaskCount() const { return static_cast<size_t>(m_inFlightTasks.load(std::memory_order_relaxed)); }

    public:
        ~TaskScheduler() { Shutdown(); }

        struct WorkerQueue {
            static constexpr int64_t Capacity = 16384;
            std::unique_ptr<Task[]> m_taskStorage;
            std::unique_ptr<std::atomic<bool>[]> m_hasTask;
            std::unique_ptr<std::atomic_flag[]> m_slotLocks;
            std::atomic<int64_t> m_top{0};
            std::atomic<int64_t> m_bottom{0};

            WorkerQueue()
                : m_taskStorage(std::make_unique<Task[]>(Capacity)),
                  m_hasTask(std::make_unique<std::atomic<bool>[]>(Capacity)),
                  m_slotLocks(std::make_unique<std::atomic_flag[]>(Capacity)) {
                for (int64_t i = 0; i < Capacity; ++i) {
                    m_hasTask[i].store(false, std::memory_order_relaxed);
                    m_slotLocks[i].clear(std::memory_order_relaxed);
                }
            }

            void LockSlot(int64_t slot) {
                while (m_slotLocks[slot].test_and_set(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
            }

            void UnlockSlot(int64_t slot) {
                m_slotLocks[slot].clear(std::memory_order_release);
            }

            ~WorkerQueue() {
                for (int64_t i = 0; i < Capacity; ++i) {
                    if (m_hasTask[i].load(std::memory_order_relaxed)) {
                        m_taskStorage[i] = Task{};
                        m_hasTask[i].store(false, std::memory_order_relaxed);
                    }
                }
            }

            bool Push(Task&& task) {
                int64_t b = m_bottom.load(std::memory_order_relaxed);
                int64_t t = m_top.load(std::memory_order_acquire);
                if (b - t >= Capacity) {
                    return false;
                }
                int64_t slot = b % Capacity;
                LockSlot(slot);
                if (m_hasTask[slot].load(std::memory_order_acquire)) {
                    UnlockSlot(slot);
                    return false;
                }
                m_taskStorage[slot] = std::move(task);
                m_hasTask[slot].store(true, std::memory_order_release);
                m_bottom.store(b + 1, std::memory_order_release);
                UnlockSlot(slot);
                return true;
            }

            bool Push(const Task& task) {
                int64_t b = m_bottom.load(std::memory_order_relaxed);
                int64_t t = m_top.load(std::memory_order_acquire);
                if (b - t >= Capacity) {
                    return false;
                }
                int64_t slot = b % Capacity;
                LockSlot(slot);
                if (m_hasTask[slot].load(std::memory_order_acquire)) {
                    UnlockSlot(slot);
                    return false;
                }
                m_taskStorage[slot] = task;
                m_hasTask[slot].store(true, std::memory_order_release);
                m_bottom.store(b + 1, std::memory_order_release);
                UnlockSlot(slot);
                return true;
            }

            bool Pop(Task& outTask) {
                int64_t b = m_bottom.load(std::memory_order_relaxed) - 1;
                m_bottom.store(b, std::memory_order_relaxed);
                std::atomic_thread_fence(std::memory_order_seq_cst);
                int64_t t = m_top.load(std::memory_order_relaxed);

                if (t <= b) {
                    bool isLast = (t == b);
                    if (isLast) {
                        if (!m_top.compare_exchange_strong(t, t + 1, 
                                                           std::memory_order_seq_cst, 
                                                           std::memory_order_relaxed)) {
                            m_bottom.store(b + 1, std::memory_order_relaxed);
                            return false;
                        }
                        m_bottom.store(b + 1, std::memory_order_relaxed);
                    }
                    
                    int64_t slot = b % Capacity;
                    LockSlot(slot);
                    bool expected = true;
                    if (m_hasTask[slot].compare_exchange_strong(expected, false, std::memory_order_seq_cst)) {
                        outTask = std::move(m_taskStorage[slot]);
                        m_taskStorage[slot] = Task{};
                        UnlockSlot(slot);
                        return true;
                    }
                    UnlockSlot(slot);
                    if (!isLast) {
                        m_bottom.store(b + 1, std::memory_order_relaxed);
                    }
                    return false;
                } else {
                    m_bottom.store(b + 1, std::memory_order_relaxed);
                    return false;
                }
            }

            bool Steal(Task& outTask) {
                int64_t t = m_top.load(std::memory_order_acquire);
                std::atomic_thread_fence(std::memory_order_seq_cst);
                int64_t b = m_bottom.load(std::memory_order_acquire);

                if (t < b) {
                    if (m_top.compare_exchange_strong(t, t + 1,
                                                       std::memory_order_seq_cst,
                                                       std::memory_order_relaxed)) {
                        int64_t slot = t % Capacity;
                        LockSlot(slot);
                        bool expected = true;
                        if (!m_hasTask[slot].compare_exchange_strong(expected, false, std::memory_order_seq_cst, std::memory_order_relaxed)) {
                            UnlockSlot(slot);
                            return false;
                        }
                        outTask = std::move(m_taskStorage[slot]);
                        m_taskStorage[slot] = Task{};
                        UnlockSlot(slot);
                        return true;
                    }
                }
                return false;
            }

            bool Empty() const {
                int64_t b = m_bottom.load(std::memory_order_relaxed);
                int64_t t = m_top.load(std::memory_order_relaxed);
                return t >= b;
            }
        };

    private:
        TaskScheduler(const TaskScheduler&) = delete;
        TaskScheduler& operator=(const TaskScheduler&) = delete;

        void WorkerLoop(size_t workerIndex);
        void ExecuteTask(Task& task);
        bool TryPopOrStealTask(Task& outTask, int callerWorkerIndex);
        void PushGlobalLocked(Task&& task);
        bool PopGlobalLocked(Task& outTask);
        TaskId EnqueueInternal(std::function<void()> work,
                               TaskPriority priority,
                               std::function<void()> onComplete,
                               std::vector<TaskId> dependencies,
                               bool isFrameTask);
        void ReleaseDependents(TaskId completedId);
        void AbortDependents(TaskId failedId);
        void CleanupFinishedTasks();

        std::vector<std::thread> m_workers;
        std::vector<std::unique_ptr<WorkerQueue>> m_localQueues;
        std::priority_queue<Task> m_queue;
        std::atomic<size_t> m_globalQueueCount{0};
        mutable std::mutex m_queueMutex;
        std::condition_variable m_condition;
        std::atomic<bool> m_running{false};
        std::atomic<bool> m_paused{false};
        std::atomic<size_t> m_pausedWorkerCount{0};
        std::condition_variable m_pauseCv;
        std::atomic<int64_t> m_taskCounter{0};
        std::atomic<int64_t> m_inFlightTasks{0};
        std::atomic<int64_t> m_activeFrameTasks{0};
        std::condition_variable m_idleCv;
        std::condition_variable m_frameTaskCv;
        std::unordered_set<TaskId> m_frameTaskIds;

        std::unordered_map<TaskId, std::shared_ptr<std::atomic<uint8_t>>> m_taskStates;

        // Dependency tracking (protected by m_queueMutex)
        std::unordered_map<TaskId, std::vector<TaskId>> m_blockedTasks;   // task -> dependents waiting on it
        std::unordered_map<TaskId, Task> m_blockedTaskData;               // full Task data for blocked tasks
        std::unordered_map<TaskId, size_t> m_dependencyCounts;            // remaining dep count per blocked task

        // Main thread dispatch
        std::vector<std::function<void()>> m_mainThreadTasks;
        std::mutex m_mainThreadMutex;

        std::unordered_map<TaskId, std::function<void()>> m_cancelCallbacks;
    };

}
