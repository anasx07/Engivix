#pragma once
#include <atomic>
#include <mutex>

namespace Engivix {

    class RefCounted;

    struct WeakRefBlock {
        std::atomic<uint32_t> WeakCount{1};
        std::atomic<RefCounted*> Target{nullptr};
        std::mutex Mutex;
    };

    class RefCounted {
    public:
        RefCounted() : m_RefCount(0), m_WeakBlock(nullptr) {}
        RefCounted(const RefCounted&) : m_RefCount(0), m_WeakBlock(nullptr) {}
        RefCounted& operator=(const RefCounted&) { return *this; }
        virtual ~RefCounted() {
            WeakRefBlock* block = m_WeakBlock.load(std::memory_order_acquire);
            if (block) {
                {
                    std::lock_guard<std::mutex> lock(block->Mutex);
                    block->Target.store(nullptr, std::memory_order_release);
                }
                if (block->WeakCount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                    delete block;
                }
            }
        }

        // Intrusive reference counting API
        void Reference() {
            m_RefCount.fetch_add(1, std::memory_order_relaxed);
        }

        bool TryReference() {
            uint32_t count = m_RefCount.load(std::memory_order_relaxed);
            while (count > 0) {
                if (m_RefCount.compare_exchange_weak(count, count + 1, 
                                                     std::memory_order_acq_rel, 
                                                     std::memory_order_relaxed)) {
                    return true;
                }
            }
            return false; // Already 0 (being destroyed!)
        }

        bool Unreference() {
            if (m_RefCount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                WeakRefBlock* block = m_WeakBlock.load(std::memory_order_acquire);
                if (block) {
                    std::lock_guard<std::mutex> lock(block->Mutex);
                    block->Target.store(nullptr, std::memory_order_release);
                }
                return true; // Safe to delete
            }
            return false;
        }

        uint32_t GetRefCount() const {
            return m_RefCount.load(std::memory_order_relaxed);
        }

        WeakRefBlock* GetWeakBlock() {
            WeakRefBlock* block = m_WeakBlock.load(std::memory_order_acquire);
            if (!block) {
                WeakRefBlock* newBlock = new WeakRefBlock();
                newBlock->Target.store(this, std::memory_order_relaxed);
                WeakRefBlock* expected = nullptr;
                if (m_WeakBlock.compare_exchange_strong(expected, newBlock, std::memory_order_release, std::memory_order_acquire)) {
                    block = newBlock;
                } else {
                    delete newBlock;
                    block = expected;
                }
            }
            return block;
        }

    private:
        std::atomic<uint32_t> m_RefCount;
        std::atomic<WeakRefBlock*> m_WeakBlock;
    };

} // namespace Engivix
