#pragma once
#include <string>
#include <vector>
#include <unordered_set>
#include <functional>
#include <memory>
#include <algorithm>
#include "Engivix/Core/TaskScheduler.h"

namespace Engivix {

    struct GraphSystemEntry {
        std::string Name;
        std::unordered_set<std::string> Reads;
        std::unordered_set<std::string> Writes;
        std::function<void()> Work;
    };

    class SystemGraph {
    public:
        SystemGraph() = default;

        void AddSystem(const std::string& name, std::unordered_set<std::string> reads, std::unordered_set<std::string> writes, std::function<void()> work) {
            GraphSystemEntry sys;
            sys.Name = name;
            sys.Reads = std::move(reads);
            sys.Writes = std::move(writes);
            sys.Work = std::move(work);
            m_Systems.push_back(std::move(sys));
            m_Dirty = true;
        }

        void Clear() {
            m_Systems.clear();
            m_Batches.clear();
            m_Dirty = false;
        }

        size_t GetSystemCount() const { return m_Systems.size(); }
        size_t GetBatchCount() { 
            if (m_Dirty) RebuildBatches(); 
            return m_Batches.size(); 
        }

        // Parallel schedule executor - builds a dynamic dependency batch list and runs non-conflicting systems concurrently!
        void Execute() {
            if (m_Dirty) {
                RebuildBatches();
            }

            if (!Service<TaskScheduler>::IsRegistered()) {
                for (const auto& batch : m_Batches) {
                    for (const auto& sys : batch) {
                        if (sys.Work) sys.Work();
                    }
                }
                return;
            }

            auto& ts = TaskScheduler::Get();

            for (const auto& batch : m_Batches) {
                if (batch.empty()) continue;

                if (batch.size() == 1) {
                    if (batch[0].Work) batch[0].Work();
                } else {
                    TaskCounter batchCounter{0};
                    for (const auto& sys : batch) {
                        if (sys.Work) {
                            ts.Dispatch(sys.Work, &batchCounter);
                        }
                    }
                    ts.WaitForCounter(batchCounter, 0);
                }
            }
        }

    private:
        // Group systems into batches where all systems in a single batch can run in parallel concurrently,
        // strictly respecting data dependencies (RAW, WAR, WAW) from definition order.
        void RebuildBatches() {
            m_Batches.clear();
            const size_t n = m_Systems.size();
            if (n == 0) {
                m_Dirty = false;
                return;
            }

            // 1. Compute direct dependencies for each system based on prior systems' data hazards
            std::vector<std::vector<size_t>> dependencies(n);
            for (size_t i = 0; i < n; ++i) {
                const auto& sysI = m_Systems[i];
                for (size_t k = 0; k < i; ++k) {
                    const auto& sysK = m_Systems[k];
                    bool dependsOnK = false;

                    // RAW or WAW: sysK writes something sysI reads or writes
                    for (const auto& w : sysK.Writes) {
                        if (sysI.Reads.count(w) || sysI.Writes.count(w)) {
                            dependsOnK = true;
                            break;
                        }
                    }
                    // WAR: sysK reads something sysI writes
                    if (!dependsOnK) {
                        for (const auto& r : sysK.Reads) {
                            if (sysI.Writes.count(r)) {
                                dependsOnK = true;
                                break;
                            }
                        }
                    }

                    if (dependsOnK) {
                        dependencies[i].push_back(k);
                    }
                }
            }

            // 2. Schedule systems into batches
            std::vector<bool> completed(n, false);
            size_t scheduledCount = 0;

            while (scheduledCount < n) {
                std::vector<GraphSystemEntry> currentBatch;
                std::vector<size_t> currentBatchIndices;
                std::unordered_set<std::string> batchReads;
                std::unordered_set<std::string> batchWrites;

                for (size_t i = 0; i < n; ++i) {
                    if (completed[i]) continue;

                    // Verify that all dependencies of system i have completed in prior batches
                    bool allDepsCompleted = true;
                    for (size_t dep : dependencies[i]) {
                        if (!completed[dep]) {
                            allDepsCompleted = false;
                            break;
                        }
                    }
                    if (!allDepsCompleted) continue;

                    // Verify no conflict with any system already in currentBatch
                    const auto& sys = m_Systems[i];
                    bool hasConflict = false;

                    for (const auto& w : sys.Writes) {
                        if (batchWrites.count(w) || batchReads.count(w)) {
                            hasConflict = true;
                            break;
                        }
                    }
                    if (!hasConflict) {
                        for (const auto& r : sys.Reads) {
                            if (batchWrites.count(r)) {
                                hasConflict = true;
                                break;
                            }
                        }
                    }

                    if (!hasConflict) {
                        currentBatch.push_back(sys);
                        currentBatchIndices.push_back(i);

                        for (const auto& r : sys.Reads) batchReads.insert(r);
                        for (const auto& w : sys.Writes) batchWrites.insert(w);
                    }
                }

                if (currentBatch.empty()) {
                    // Fallback to avoid infinite loop in cyclic configurations
                    for (size_t i = 0; i < n; ++i) {
                        if (!completed[i]) {
                            currentBatch.push_back(m_Systems[i]);
                            currentBatchIndices.push_back(i);
                            break;
                        }
                    }
                }

                for (size_t idx : currentBatchIndices) {
                    completed[idx] = true;
                    scheduledCount++;
                }

                m_Batches.push_back(std::move(currentBatch));
            }

            m_Dirty = false;
        }

    private:
        std::vector<GraphSystemEntry> m_Systems;
        std::vector<std::vector<GraphSystemEntry>> m_Batches;
        bool m_Dirty = false;
    };

} // namespace Engivix
