#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/Memory.h"
#include <cstdlib>
#include <algorithm>
#include <optional>

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#define ENG_CPU_PAUSE() _mm_pause()
#else
#define ENG_CPU_PAUSE() std::this_thread::yield()
#endif

namespace Engivix {

    TaskScheduler& TaskScheduler::Get() {
        if (!Service<TaskScheduler>::IsRegistered()) {
            static TaskScheduler fallback;
            ServiceRegistry::SetInstance(ServiceId<TaskScheduler>::Get(), &fallback);
            return fallback;
        }
        return Service<TaskScheduler>::Get();
    }

    void TaskScheduler::Initialize(size_t workerCount) {
        if (m_running) return;

        if (workerCount == 0) {
            // Check for env override
            const char* envVal = std::getenv("ENGIVIX_WORKER_THREADS");
            if (envVal) {
                char* end = nullptr;
                long val = std::strtol(envVal, &end, 10);
                if (end != envVal && val > 0) {
                    workerCount = static_cast<size_t>(val);
                }
            }
        }

        if (workerCount == 0) {
            unsigned int cores = std::thread::hardware_concurrency();
            workerCount = cores > 1 ? cores - 1 : 1;
        }

        m_paused.store(false, std::memory_order_relaxed);
        m_globalQueueCount.store(0, std::memory_order_relaxed);
        m_localQueues.clear();
        m_localQueues.reserve(workerCount);
        for (size_t i = 0; i < workerCount; ++i) {
            m_localQueues.push_back(std::make_unique<WorkerQueue>());
        }
        m_running.store(true, std::memory_order_release);

        m_workers.reserve(workerCount);
        for (size_t i = 0; i < workerCount; ++i) {
            m_workers.emplace_back(&TaskScheduler::WorkerLoop, this, i);
        }
        ENG_CORE_INFO("TaskScheduler: Started with {} workers", workerCount);
    }

    void TaskScheduler::Shutdown() {
        if (!m_running) return;
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            m_running = false;
            m_condition.notify_all();
            m_idleCv.notify_all();
            m_frameTaskCv.notify_all();
            m_pauseCv.notify_all();
        }

        for (auto& worker : m_workers) {
            if (worker.joinable()) worker.join();
        }
        m_workers.clear();

        // Execute remaining main thread tasks
        std::vector<std::function<void()>> remainingTasks;
        {
            std::lock_guard<std::mutex> lock(m_mainThreadMutex);
            remainingTasks.swap(m_mainThreadTasks);
        }
        for (auto& task : remainingTasks) {
            if (task) {
                try {
                    task();
                } catch (const std::exception& e) {
                    ENG_CORE_ERROR("TaskScheduler: Exception executing remaining main thread task during shutdown: {}", e.what());
                } catch (...) {
                    ENG_CORE_ERROR("TaskScheduler: Unknown exception executing remaining main thread task during shutdown");
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            m_localQueues.clear();
            m_paused.store(false, std::memory_order_relaxed);
            for (auto ftId : m_frameTaskIds) {
                FrameAlloc::EndFrameTask();
            }
            m_frameTaskIds.clear();
            m_activeFrameTasks.store(0, std::memory_order_relaxed);
            m_inFlightTasks.store(0, std::memory_order_relaxed);
            m_taskStates.clear();
            m_blockedTasks.clear();
            m_blockedTaskData.clear();
            m_dependencyCounts.clear();
            m_cancelCallbacks.clear();
            while (!m_queue.empty()) m_queue.pop();
            m_globalQueueCount.store(0, std::memory_order_release);
        }

        ENG_CORE_INFO("TaskScheduler: Shut down");
    }

    thread_local int t_WorkerIndex = -1;

    namespace {
        void ExecuteInlineWork(const std::function<void()>& work, const char* contextLabel) {
            try {
                work();
            } catch (const std::exception& e) {
                ENG_CORE_ERROR("TaskScheduler: Exception in {}: {}", contextLabel, e.what());
            } catch (...) {
                ENG_CORE_ERROR("TaskScheduler: Unknown exception in {}", contextLabel);
            }
        }
    }

    void TaskScheduler::Dispatch(std::function<void()> work,
                                 TaskCounter* counter,
                                 TaskPriority priority) {
        if (!work) return;

        if (counter) {
            counter->fetch_add(1, std::memory_order_acq_rel);
        }

        if (!m_running.load(std::memory_order_acquire) || m_workers.empty()) {
            ExecuteInlineWork(work, "synchronous dispatched task");
            if (counter) {
                counter->fetch_sub(1, std::memory_order_acq_rel);
            }
            return;
        }

        TaskId id = ++m_taskCounter;
        Task task;
        task.Work = std::move(work);
        task.Priority = priority;
        task.Order = static_cast<int64_t>(id);
        task.Id = id;
        task.Counter = counter;

        m_inFlightTasks.fetch_add(1, std::memory_order_relaxed);

        if (t_WorkerIndex >= 0 && t_WorkerIndex < static_cast<int>(m_localQueues.size()) && m_localQueues[t_WorkerIndex]) {
            if (m_localQueues[t_WorkerIndex]->Push(std::move(task))) {
                m_condition.notify_one();
                return;
            }
        }

        bool runShutdownFallback = false;
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            if (!m_running.load(std::memory_order_relaxed)) {
                m_inFlightTasks.fetch_sub(1, std::memory_order_acq_rel);
                runShutdownFallback = true;
            } else {
                PushGlobalLocked(std::move(task));
            }
        }
        if (runShutdownFallback) {
            ExecuteInlineWork(task.Work, "shutdown fallback dispatched task");
            if (counter) {
                counter->fetch_sub(1, std::memory_order_acq_rel);
            }
            return;
        }
        m_condition.notify_one();
    }

    void TaskScheduler::ParallelFor(uint32_t count,
                                    uint32_t batchSize,
                                    const std::function<void(uint32_t startIndex, uint32_t batchCount)>& work,
                                    TaskPriority priority) {
        if (count == 0 || !work) return;
        if (batchSize == 0) batchSize = 1;

        if (!m_running.load(std::memory_order_acquire) || m_workers.empty() || count <= batchSize) {
            ExecuteInlineWork([&work, count]() { work(0, count); }, "synchronous ParallelFor");
            return;
        }

        const uint32_t numBatches = (count + batchSize - 1) / batchSize;
        TaskCounter localCounter{static_cast<int32_t>(numBatches - 1)};
        m_inFlightTasks.fetch_add(static_cast<int64_t>(numBatches - 1), std::memory_order_relaxed);

        const bool onWorker = (t_WorkerIndex >= 0 && t_WorkerIndex < static_cast<int>(m_localQueues.size()) && m_localQueues[t_WorkerIndex]);
        std::vector<Task> overflowTasks;
        bool runShutdownFallback = false;

        if (onWorker) {
            for (uint32_t b = 1; b < numBatches; ++b) {
                uint32_t startIdx = b * batchSize;
                uint32_t batchCount = std::min(batchSize, count - startIdx);
                TaskId id = ++m_taskCounter;
                Task task;
                task.Work = [&work, startIdx, batchCount]() { work(startIdx, batchCount); };
                task.Priority = priority;
                task.Order = static_cast<int64_t>(id);
                task.Id = id;
                task.Counter = &localCounter;
                if (!m_localQueues[t_WorkerIndex]->Push(std::move(task))) {
                    overflowTasks.push_back(std::move(task));
                }
            }
            if (!overflowTasks.empty()) {
                std::lock_guard<std::mutex> lock(m_queueMutex);
                for (auto& t : overflowTasks) {
                    PushGlobalLocked(std::move(t));
                }
            }
        } else {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            if (!m_running.load(std::memory_order_relaxed)) {
                m_inFlightTasks.fetch_sub(static_cast<int64_t>(numBatches - 1), std::memory_order_acq_rel);
                runShutdownFallback = true;
            } else {
                for (uint32_t b = 1; b < numBatches; ++b) {
                    uint32_t startIdx = b * batchSize;
                    uint32_t batchCount = std::min(batchSize, count - startIdx);
                    TaskId id = ++m_taskCounter;
                    Task task;
                    task.Work = [&work, startIdx, batchCount]() { work(startIdx, batchCount); };
                    task.Priority = priority;
                    task.Order = static_cast<int64_t>(id);
                    task.Id = id;
                    task.Counter = &localCounter;
                    PushGlobalLocked(std::move(task));
                }
            }
        }

        if (runShutdownFallback) {
            ExecuteInlineWork([&work, count]() { work(0, count); }, "shutdown fallback ParallelFor");
            return;
        }

        m_condition.notify_all();

        // Execute batch 0 directly inline on calling thread before helping steal remaining batches
        uint32_t firstBatchCount = std::min(batchSize, count);
        ExecuteInlineWork([&work, firstBatchCount]() { work(0, firstBatchCount); }, "ParallelFor inline batch");

        WaitForCounter(localCounter, 0);
    }

    void TaskScheduler::DispatchParallelFor(uint32_t count,
                                            uint32_t batchSize,
                                            const std::function<void(uint32_t startIndex, uint32_t batchCount)>& work,
                                            TaskCounter& counter,
                                            TaskPriority priority) {
        if (count == 0 || !work) return;
        if (batchSize == 0) batchSize = 1;

        if (!m_running.load(std::memory_order_acquire) || m_workers.empty() || count <= batchSize) {
            counter.fetch_add(1, std::memory_order_acq_rel);
            ExecuteInlineWork([&work, count]() { work(0, count); }, "synchronous DispatchParallelFor");
            counter.fetch_sub(1, std::memory_order_acq_rel);
            return;
        }

        const uint32_t numBatches = (count + batchSize - 1) / batchSize;
        counter.fetch_add(static_cast<int32_t>(numBatches), std::memory_order_acq_rel);
        m_inFlightTasks.fetch_add(static_cast<int64_t>(numBatches), std::memory_order_relaxed);

        bool runShutdownFallback = false;
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            if (!m_running.load(std::memory_order_relaxed)) {
                m_inFlightTasks.fetch_sub(static_cast<int64_t>(numBatches), std::memory_order_acq_rel);
                counter.fetch_sub(static_cast<int32_t>(numBatches), std::memory_order_acq_rel);
                runShutdownFallback = true;
            } else {
                for (uint32_t b = 0; b < numBatches; ++b) {
                    uint32_t startIdx = b * batchSize;
                    uint32_t batchCount = std::min(batchSize, count - startIdx);
                    TaskId id = ++m_taskCounter;
                    Task task;
                    task.Work = [work, startIdx, batchCount]() { work(startIdx, batchCount); };
                    task.Priority = priority;
                    task.Order = static_cast<int64_t>(id);
                    task.Id = id;
                    task.Counter = &counter;
                    PushGlobalLocked(std::move(task));
                }
            }
        }
        if (runShutdownFallback) {
            ExecuteInlineWork([&work, count]() { work(0, count); }, "shutdown fallback DispatchParallelFor");
            return;
        }
        m_condition.notify_all();
    }

    void TaskScheduler::WaitForCounter(TaskCounter& counter, int32_t targetValue) {
        while (counter.load(std::memory_order_acquire) > targetValue) {
            if (m_paused.load(std::memory_order_acquire)) {
                const bool isWorker = t_WorkerIndex >= 0 &&
                    t_WorkerIndex < static_cast<int>(m_workers.size());
                std::unique_lock<std::mutex> lock(m_queueMutex);
                if (m_paused.load(std::memory_order_acquire)) {
                    if (isWorker) {
                        m_pausedWorkerCount.fetch_add(1, std::memory_order_relaxed);
                        m_pauseCv.notify_all();
                    }
                    m_pauseCv.wait(lock, [this]() {
                        return !m_paused.load(std::memory_order_acquire) ||
                               !m_running.load(std::memory_order_acquire);
                    });
                    if (isWorker) {
                        m_pausedWorkerCount.fetch_sub(1, std::memory_order_relaxed);
                    }
                }
                continue;
            }

            Task task;
            if (!m_paused.load(std::memory_order_relaxed) && TryPopOrStealTask(task, t_WorkerIndex)) {
                ExecuteTask(task);
                continue;
            }

            if (counter.load(std::memory_order_acquire) <= targetValue) {
                break;
            }

            if (!m_running.load(std::memory_order_acquire) && m_workers.empty()) {
                break;
            }

            constexpr int kBriefSpins = 64;
            bool finishedDuringSpin = false;
            for (int spin = 0; spin < kBriefSpins; ++spin) {
                if (counter.load(std::memory_order_acquire) <= targetValue) {
                    finishedDuringSpin = true;
                    break;
                }
                ENG_CPU_PAUSE();
            }
            if (finishedDuringSpin) {
                break;
            }

            std::this_thread::yield();
        }
    }

    TaskId TaskScheduler::Enqueue(std::function<void()> work,
                                 TaskPriority priority,
                                 std::function<void()> onComplete,
                                 std::vector<TaskId> dependencies) {
        return EnqueueInternal(std::move(work), priority, std::move(onComplete), std::move(dependencies), false);
    }

    TaskId TaskScheduler::EnqueueFrameTask(std::function<void()> work,
                                          TaskPriority priority,
                                          std::function<void()> onComplete,
                                          std::vector<TaskId> dependencies) {
        return EnqueueInternal(std::move(work), priority, std::move(onComplete), std::move(dependencies), true);
    }

    TaskId TaskScheduler::EnqueueInternal(std::function<void()> work,
                                          TaskPriority priority,
                                          std::function<void()> onComplete,
                                          std::vector<TaskId> dependencies,
                                          bool isFrameTask) {
        if (!m_running || !work) {
            if (work) {
                std::optional<ScopedFrameTask> frameGuard;
                if (isFrameTask) frameGuard.emplace();
                try {
                    work();
                } catch (const std::exception& e) {
                    ENG_CORE_ERROR("TaskScheduler: Exception in synchronous task execution: {}", e.what());
                } catch (...) {
                    ENG_CORE_ERROR("TaskScheduler: Unknown exception in synchronous task execution");
                }
            }
            if (onComplete) {
                try {
                    onComplete();
                } catch (const std::exception& e) {
                    ENG_CORE_ERROR("TaskScheduler: Exception in onComplete task: {}", e.what());
                } catch (...) {
                    ENG_CORE_ERROR("TaskScheduler: Unknown exception in onComplete task");
                }
            }
            return 0;
        }

        TaskId id = ++m_taskCounter;
        Task task{std::move(work), std::move(onComplete), priority, static_cast<int64_t>(id), id};
        task.State = std::make_shared<std::atomic<uint8_t>>(0); // State = Pending (0)
        task.IsFrameTask = isFrameTask;

        if (isFrameTask) {
            FrameAlloc::BeginFrameTask();
            m_activeFrameTasks.fetch_add(1, std::memory_order_relaxed);
        }
        m_inFlightTasks.fetch_add(1, std::memory_order_relaxed);

        bool isTaskReady = false;
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            m_taskStates[id] = task.State;
            if (isFrameTask) {
                m_frameTaskIds.insert(id);
            }

            if (dependencies.empty()) {
                if (t_WorkerIndex >= 0 && t_WorkerIndex < (int)m_localQueues.size()) {
                    if (!m_localQueues[t_WorkerIndex]->Push(std::move(task))) {
                        PushGlobalLocked(std::move(task));
                    }
                } else {
                    PushGlobalLocked(std::move(task));
                }
                isTaskReady = true;
            } else {
                // Count unmet dependencies
                size_t remaining = 0;
                for (auto depId : dependencies) {
                    if (depId != 0) {
                        bool isCompleted = true;
                        auto stateIt = m_taskStates.find(depId);
                        if (stateIt != m_taskStates.end()) {
                            uint8_t s = stateIt->second->load(std::memory_order_relaxed) & 0x03;
                            isCompleted = (s == 2 || s == 3); // Completed or Cancelled
                        }
                        if (!isCompleted) {
                            ++remaining;
                            // Mark dependency as having dependents (Bit 7 = 0x80)
                            if (stateIt != m_taskStates.end()) {
                                stateIt->second->fetch_or(0x80, std::memory_order_relaxed);
                            }
                        }
                    }
                }

                if (remaining == 0) {
                    if (t_WorkerIndex >= 0 && t_WorkerIndex < (int)m_localQueues.size()) {
                        if (!m_localQueues[t_WorkerIndex]->Push(std::move(task))) {
                            PushGlobalLocked(std::move(task));
                        }
                    } else {
                        PushGlobalLocked(std::move(task));
                    }
                    isTaskReady = true;
                } else {
                    m_dependencyCounts[id] = remaining;
                    m_blockedTaskData[id] = std::move(task);
                    for (auto depId : dependencies) {
                        auto stateIt = m_taskStates.find(depId);
                        if (stateIt != m_taskStates.end()) {
                            uint8_t s = stateIt->second->load(std::memory_order_relaxed) & 0x03;
                            if (s != 2 && s != 3) {
                                m_blockedTasks[depId].push_back(id);
                            }
                        }
                    }
                }
            }
        }

        if (isTaskReady) {
            m_condition.notify_one();
        }
        return id;
    }

    void TaskScheduler::EnqueueMainThread(std::function<void()> work) {
        std::lock_guard<std::mutex> lock(m_mainThreadMutex);
        m_mainThreadTasks.push_back(std::move(work));
    }

    bool TaskScheduler::Cancel(TaskId id) {
        if (id == 0) return false;
        std::lock_guard<std::mutex> lock(m_queueMutex);
        auto stateIt = m_taskStates.find(id);
        if (stateIt != m_taskStates.end()) {
            uint8_t stateVal = stateIt->second->load(std::memory_order_acquire);
            while ((stateVal & 0x03) == 0) { // Pending
                uint8_t target = (stateVal & 0x80) | 3; // Cancelled
                if (stateIt->second->compare_exchange_weak(stateVal, target, std::memory_order_seq_cst, std::memory_order_relaxed)) {
                    bool isFrameTask = (m_frameTaskIds.erase(id) > 0);
                    m_blockedTaskData.erase(id);
                    m_dependencyCounts.erase(id);

                    auto cancelIt = m_cancelCallbacks.find(id);
                    if (cancelIt != m_cancelCallbacks.end()) {
                        cancelIt->second();
                        m_cancelCallbacks.erase(cancelIt);
                    }

                    if (isFrameTask) {
                        m_activeFrameTasks.fetch_sub(1, std::memory_order_acq_rel);
                        FrameAlloc::EndFrameTask();
                        m_frameTaskCv.notify_all();
                    }
                    m_inFlightTasks.fetch_sub(1, std::memory_order_acq_rel);
                    m_idleCv.notify_all();

                    ReleaseDependents(id);
                    return true;
                }
            }
        }
        return false;
    }

    void TaskScheduler::DispatchMainThread() {
        std::vector<std::function<void()>> tasks;
        {
            std::lock_guard<std::mutex> lock(m_mainThreadMutex);
            tasks.swap(m_mainThreadTasks);
        }
        for (auto& task : tasks) {
            if (task) {
                ExecuteInlineWork(task, "main thread task");
            }
        }

        CleanupFinishedTasks();
    }

    size_t TaskScheduler::GetQueuedTaskCount() const {
        std::lock_guard<std::mutex> lock(m_queueMutex);
        return m_queue.size();
    }

    uint8_t TaskScheduler::GetTaskState(TaskId id) const {
        std::lock_guard<std::mutex> lock(m_queueMutex);
        auto it = m_taskStates.find(id);
        if (it != m_taskStates.end() && it->second) {
            return it->second->load(std::memory_order_relaxed) & 0x03;
        }
        return 0xFF; // Not found / Cleaned up
    }

    void TaskScheduler::Pause() {
        if (!m_running || m_paused) return;
        std::unique_lock<std::mutex> lock(m_queueMutex);
        m_paused = true;
        m_condition.notify_all();

        m_pauseCv.wait(lock, [this]() {
            return m_pausedWorkerCount.load(std::memory_order_relaxed) >= m_workers.size() || !m_running;
        });
        ENG_CORE_INFO("TaskScheduler: Synchronization barrier reached (all {} workers paused).", m_workers.size());
    }

    void TaskScheduler::Resume() {
        if (!m_running || !m_paused) return;
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            m_paused = false;
        }
        m_pauseCv.notify_all();
        m_condition.notify_all();
        ENG_CORE_INFO("TaskScheduler: Workers resumed.");
    }

    void TaskScheduler::ExecuteTask(Task& task) {
        if (!task.Work) return;

        // Fast-path counter/fire-and-forget job without heap TaskState or dependency map locking
        if (!task.State) {
            ExecuteInlineWork(task.Work, "fast-path worker task");
            task.Work = nullptr;
            if (task.Counter) {
                task.Counter->fetch_sub(1, std::memory_order_acq_rel);
            }
            if (m_inFlightTasks.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                m_idleCv.notify_all();
            }
            return;
        }

        bool isFrameTask = task.IsFrameTask;
        uint8_t stateVal = task.State->load(std::memory_order_acquire);
        bool claimedExecution = false;
        while ((stateVal & 0x03) == 0) { // Pending
            uint8_t target = (stateVal & 0x80) | 1; // Executing (preserve 0x80 dependent bit)
            // Retry on spurious CAS failure if EnqueueInternal concurrently sets bit 7 (0x80).
            if (task.State->compare_exchange_weak(stateVal, target, std::memory_order_seq_cst, std::memory_order_relaxed)) {
                claimedExecution = true;
                break;
            }
        }
        if (claimedExecution) {
            bool success = false;
            try {
                task.Work();
                success = true;
            } catch (const std::exception& e) {
                ENG_CORE_ERROR("TaskScheduler: Exception in worker task: {}", e.what());
            } catch (...) {
                ENG_CORE_ERROR("TaskScheduler: Unknown exception in worker task");
            }

            {
                std::lock_guard<std::mutex> lock(m_queueMutex);
                uint8_t liveState = task.State->load(std::memory_order_relaxed);
                uint8_t finalState = (liveState & 0x80) | (success ? 2 : 3); // 2: Completed, 3: Failed
                task.State->store(finalState, std::memory_order_release);

                m_cancelCallbacks.erase(task.Id);
                if (isFrameTask) {
                    m_frameTaskIds.erase(task.Id);
                }
                if (success) {
                    ReleaseDependents(task.Id);
                } else {
                    AbortDependents(task.Id);
                }
            }

            // Dispatch OnComplete to main thread after work completes successfully
            if (task.OnComplete && success) {
                std::lock_guard<std::mutex> lock(m_mainThreadMutex);
                m_mainThreadTasks.push_back(std::move(task.OnComplete));
            }

            task.Work = nullptr;
            task.OnComplete = nullptr;

            if (task.Counter) {
                task.Counter->fetch_sub(1, std::memory_order_acq_rel);
            }

            if (isFrameTask) {
                m_activeFrameTasks.fetch_sub(1, std::memory_order_acq_rel);
                FrameAlloc::EndFrameTask();
                m_frameTaskCv.notify_all();
            }

            if (m_inFlightTasks.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                m_idleCv.notify_all();
            }
        }
    }

    void TaskScheduler::PushGlobalLocked(Task&& task) {
        m_queue.push(std::move(task));
        m_globalQueueCount.store(m_queue.size(), std::memory_order_release);
    }

    bool TaskScheduler::PopGlobalLocked(Task& outTask) {
        if (m_queue.empty()) return false;
        outTask = std::move(const_cast<Task&>(m_queue.top()));
        m_queue.pop();
        m_globalQueueCount.store(m_queue.size(), std::memory_order_release);
        return true;
    }

    bool TaskScheduler::TryPopOrStealTask(Task& outTask, int callerWorkerIndex) {
        if (!m_running.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            return PopGlobalLocked(outTask);
        }

        if (callerWorkerIndex >= 0 && callerWorkerIndex < static_cast<int>(m_localQueues.size()) && m_localQueues[callerWorkerIndex]) {
            if (m_localQueues[callerWorkerIndex]->Pop(outTask)) {
                return true;
            }
        }

        if (!m_localQueues.empty()) {
            const size_t queueCount = m_localQueues.size();
            const size_t startIdx = (callerWorkerIndex >= 0) ? static_cast<size_t>(callerWorkerIndex + 1) : 0;
            for (size_t i = 0; i < queueCount; ++i) {
                const size_t stealIdx = (startIdx + i) % queueCount;
                if (static_cast<int>(stealIdx) != callerWorkerIndex && m_localQueues[stealIdx] && m_localQueues[stealIdx]->Steal(outTask)) {
                    return true;
                }
            }
        }

        if (m_globalQueueCount.load(std::memory_order_acquire) > 0) {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            if (PopGlobalLocked(outTask)) {
                if (!m_queue.empty()) {
                    m_condition.notify_one();
                }
                return true;
            }
        }

        return false;
    }

    void TaskScheduler::FlushWorkerQueues() {
        if (!m_running) return;

        while (m_inFlightTasks.load(std::memory_order_acquire) > 0) {
            Task task;
            if (TryPopOrStealTask(task, t_WorkerIndex)) {
                ExecuteTask(task);
            } else {
                if (m_inFlightTasks.load(std::memory_order_acquire) == 0) {
                    break;
                }
                std::unique_lock<std::mutex> lock(m_queueMutex);
                if (m_inFlightTasks.load(std::memory_order_acquire) == 0) {
                    break;
                }
                m_idleCv.wait_for(lock, std::chrono::microseconds(50), [this]() {
                    return m_inFlightTasks.load(std::memory_order_acquire) == 0 || !m_running;
                });
            }
        }
    }

    void TaskScheduler::WaitForFrameTasks() {
        if (!m_running) return;

        while (m_activeFrameTasks.load(std::memory_order_acquire) > 0) {
            Task task;
            if (TryPopOrStealTask(task, t_WorkerIndex)) {
                ExecuteTask(task);
            } else {
                if (m_activeFrameTasks.load(std::memory_order_acquire) == 0) {
                    break;
                }
                std::unique_lock<std::mutex> lock(m_queueMutex);
                if (m_activeFrameTasks.load(std::memory_order_acquire) == 0) {
                    break;
                }
                m_frameTaskCv.wait_for(lock, std::chrono::microseconds(50), [this]() {
                    return m_activeFrameTasks.load(std::memory_order_acquire) == 0 || !m_running;
                });
            }
        }
    }

    void TaskScheduler::WorkerLoop(size_t workerIndex) {
        t_WorkerIndex = (int)workerIndex;

        while (m_running) {
            // Check synchronization barrier
            if (m_paused) {
                std::unique_lock<std::mutex> lock(m_queueMutex);
                m_pausedWorkerCount.fetch_add(1, std::memory_order_relaxed);
                m_pauseCv.notify_all();
                m_pauseCv.wait(lock, [this]() {
                    return !m_paused || !m_running;
                });
                m_pausedWorkerCount.fetch_sub(1, std::memory_order_relaxed);
                if (!m_running) {
                    t_WorkerIndex = -1;
                    return;
                }
            }

            Task task;
            bool foundTask = false;

            // 1. Try to pop from our local queue
            if (workerIndex < m_localQueues.size()) {
                foundTask = m_localQueues[workerIndex]->Pop(task);
            }

            // 2. If empty, try to steal from other workers
            if (!foundTask && !m_localQueues.empty()) {
                for (size_t i = 0; i < m_localQueues.size(); ++i) {
                    size_t stealIndex = (workerIndex + i + 1) % m_localQueues.size();
                    if (m_localQueues[stealIndex]->Steal(task)) {
                        foundTask = true;
                        break;
                    }
                }
            }

            // 2b. Fast check global queue before spinning so MainThread ParallelFor batches execute immediately
            if (!foundTask && m_globalQueueCount.load(std::memory_order_acquire) > 0) {
                std::lock_guard<std::mutex> lock(m_queueMutex);
                if (PopGlobalLocked(task)) {
                    foundTask = true;
                    if (!m_queue.empty()) {
                        m_condition.notify_one();
                    }
                }
            }

            // 3. If still empty, perform adaptive spinning before resorting to OS-level sleeping
            if (!foundTask) {
                constexpr int MaxSpins = 2000;
                for (int spin = 0; spin < MaxSpins; ++spin) {
                    if (m_globalQueueCount.load(std::memory_order_acquire) > 0 || !m_running || m_paused.load(std::memory_order_relaxed)) {
                        break;
                    }
                    if (workerIndex < m_localQueues.size() && !m_localQueues[workerIndex]->Empty()) {
                        foundTask = m_localQueues[workerIndex]->Pop(task);
                        if (foundTask) break;
                    }

                    bool anyFound = false;
                    for (size_t i = 0; i < m_localQueues.size(); ++i) {
                        size_t stealIndex = (workerIndex + i + 1) % m_localQueues.size();
                        if (!m_localQueues[stealIndex]->Empty() && m_localQueues[stealIndex]->Steal(task)) {
                            foundTask = true;
                            anyFound = true;
                            break;
                        }
                    }
                    if (anyFound) break;

                    ENG_CPU_PAUSE();
                }
            }

            // 4. If still empty, check global queue / wait
            if (!foundTask) {
                std::unique_lock<std::mutex> lock(m_queueMutex);
                m_condition.wait(lock, [this] { 
                    bool anyLocal = false;
                    for (const auto& q : m_localQueues) {
                        if (q && !q->Empty()) {
                            anyLocal = true;
                            break;
                        }
                    }
                    return !m_queue.empty() || anyLocal || !m_running || m_paused.load(std::memory_order_relaxed); 
                });

                if (!m_running && m_queue.empty()) {
                    bool anyLocal = false;
                    for (const auto& q : m_localQueues) {
                        if (q && !q->Empty()) {
                            anyLocal = true;
                            break;
                        }
                    }
                    if (!anyLocal) {
                        t_WorkerIndex = -1;
                        return;
                    }
                }

                if (PopGlobalLocked(task)) {
                    foundTask = true;
                    if (!m_queue.empty()) {
                        m_condition.notify_one();
                    }
                }
            }

            if (foundTask) {
                ExecuteTask(task);
            } else {
                std::this_thread::yield();
            }
        }
        t_WorkerIndex = -1;
    }

    void TaskScheduler::ReleaseDependents(TaskId completedId) {
        auto depIt = m_blockedTasks.find(completedId);
        if (depIt == m_blockedTasks.end()) return;

        bool unblockedAny = false;
        for (auto& dependentId : depIt->second) {
            auto countIt = m_dependencyCounts.find(dependentId);
            if (countIt == m_dependencyCounts.end()) {
                continue;
            }
            if (--countIt->second == 0) {
                auto dataIt = m_blockedTaskData.find(dependentId);
                if (dataIt != m_blockedTaskData.end()) {
                    PushGlobalLocked(std::move(dataIt->second));
                    m_blockedTaskData.erase(dataIt);
                    unblockedAny = true;
                }
                m_dependencyCounts.erase(countIt);
            }
        }
        m_blockedTasks.erase(depIt);
        if (unblockedAny) {
            m_condition.notify_all();
        }
    }

    void TaskScheduler::AbortDependents(TaskId failedId) {
        auto depIt = m_blockedTasks.find(failedId);
        if (depIt == m_blockedTasks.end()) return;

        std::vector<TaskId> toAbort = std::move(depIt->second);
        m_blockedTasks.erase(depIt);

        for (size_t i = 0; i < toAbort.size(); ++i) {
            TaskId depId = toAbort[i];

            auto stateIt = m_taskStates.find(depId);
            if (stateIt != m_taskStates.end() && stateIt->second) {
                uint8_t stateVal = stateIt->second->load(std::memory_order_relaxed);
                uint8_t target = (stateVal & 0x80) | 3; // Failed / Aborted (3)
                stateIt->second->store(target, std::memory_order_release);
            }

            auto cancelIt = m_cancelCallbacks.find(depId);
            if (cancelIt != m_cancelCallbacks.end()) {
                cancelIt->second();
                m_cancelCallbacks.erase(cancelIt);
            }

            bool isFrameTask = (m_frameTaskIds.erase(depId) > 0);
            m_blockedTaskData.erase(depId);
            m_dependencyCounts.erase(depId);

            if (isFrameTask) {
                m_activeFrameTasks.fetch_sub(1, std::memory_order_acq_rel);
                FrameAlloc::EndFrameTask();
                m_frameTaskCv.notify_all();
            }
            m_inFlightTasks.fetch_sub(1, std::memory_order_acq_rel);
            m_idleCv.notify_all();

            // Cascade abort to any tasks blocked on depId
            auto cascadeIt = m_blockedTasks.find(depId);
            if (cascadeIt != m_blockedTasks.end()) {
                for (auto nextDepId : cascadeIt->second) {
                    toAbort.push_back(nextDepId);
                }
                m_blockedTasks.erase(cascadeIt);
            }
        }
    }

    void TaskScheduler::CleanupFinishedTasks() {
        std::lock_guard<std::mutex> lock(m_queueMutex);
        for (auto it = m_taskStates.begin(); it != m_taskStates.end(); ) {
            uint8_t s = it->second->load(std::memory_order_relaxed) & 0x03;
            if (s == 2 || s == 3) { // Completed or Cancelled
                it = m_taskStates.erase(it);
            } else {
                ++it;
            }
        }
    }

}
