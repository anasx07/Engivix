#include "Engivix/Core/Memory.h"
#include "Engivix/Core/Log.h"
#include <cstdlib>
#include <cstring>
#include <thread>
#include <condition_variable>
#include <limits>

namespace Engivix {

    // ═══════════════════════════════════════════════════════════════
    //  LinearAllocator (with optional chained overflow pages)
    // ═══════════════════════════════════════════════════════════════

    LinearAllocator::LinearAllocator() {}

    LinearAllocator::LinearAllocator(size_t sizeBytes, bool allowChaining) {
        Init(sizeBytes, allowChaining);
    }

    LinearAllocator::~LinearAllocator() {
        Shutdown();
    }

    LinearAllocator::Page* LinearAllocator::AllocatePage(size_t sizeBytes) {
        constexpr size_t kMaxAlign = kSimdAlign64;
        if (sizeBytes == 0 || sizeBytes > std::numeric_limits<size_t>::max() - kMaxAlign) {
            ENG_CORE_ERROR("LinearAllocator: Invalid sizeBytes {}", sizeBytes);
            return nullptr;
        }
        void* raw = std::malloc(sizeBytes + kMaxAlign);
        if (!raw) {
            ENG_CORE_ERROR("LinearAllocator: Failed to allocate {} bytes", sizeBytes);
            return nullptr;
        }
        Page* page = new (std::nothrow) Page();
        if (!page) {
            std::free(raw);
            return nullptr;
        }
        const uintptr_t aligned = (reinterpret_cast<uintptr_t>(raw) + kMaxAlign - 1) & ~(kMaxAlign - 1);
        page->buffer = reinterpret_cast<char*>(aligned);
        page->original = raw;
        page->capacity = sizeBytes;
        page->offset.store(0, std::memory_order_relaxed);
        page->next.store(nullptr, std::memory_order_relaxed);
        return page;
    }

    void* LinearAllocator::TryAllocateFromPage(Page* page, size_t size, size_t alignment) {
        if (!page || !page->buffer || size > page->capacity || alignment > page->capacity) {
            return nullptr;
        }
        const uintptr_t baseAddress = reinterpret_cast<uintptr_t>(page->buffer);
        if (m_ThreadLocal) {
            // Zero-atomic, zero-CAS bump-pointer fast path for thread-local arenas.
            const size_t currentOffset = page->tlOffset;
            if (currentOffset > std::numeric_limits<size_t>::max() - baseAddress ||
                baseAddress + currentOffset > std::numeric_limits<uintptr_t>::max() - (alignment - 1)) {
                return nullptr;
            }
            const uintptr_t currentAddress = baseAddress + currentOffset;
            const uintptr_t alignedAddress = (currentAddress + alignment - 1) & ~(static_cast<uintptr_t>(alignment) - 1);
            const size_t aligned = static_cast<size_t>(alignedAddress - baseAddress);
            if (aligned > page->capacity || size > page->capacity - aligned) {
                return nullptr;
            }
            page->tlOffset = aligned + size;
            return page->buffer + aligned;
        }

        size_t currentOffset = page->offset.load(std::memory_order_relaxed);
        size_t aligned = 0;
        size_t nextOffset = 0;

        do {
            if (currentOffset > std::numeric_limits<size_t>::max() - baseAddress ||
                baseAddress + currentOffset > std::numeric_limits<uintptr_t>::max() - (alignment - 1)) {
                return nullptr;
            }
            const uintptr_t currentAddress = baseAddress + currentOffset;
            const uintptr_t alignedAddress = (currentAddress + alignment - 1) & ~(static_cast<uintptr_t>(alignment) - 1);
            aligned = static_cast<size_t>(alignedAddress - baseAddress);
            if (aligned > page->capacity || size > page->capacity - aligned) {
                return nullptr;
            }
            nextOffset = aligned + size;
        } while (!page->offset.compare_exchange_weak(currentOffset, nextOffset, std::memory_order_relaxed));

        return page->buffer + aligned;
    }

    void LinearAllocator::Init(size_t sizeBytes, bool allowChaining) {
        Shutdown();
        m_AllowChaining = allowChaining;
        if (sizeBytes == 0) {
            ENG_CORE_ERROR("LinearAllocator: Invalid sizeBytes {}", sizeBytes);
            return;
        }
        Page* head = AllocatePage(sizeBytes);
        if (!head) return;
        m_HeadPage = head;
        m_TlCurrentPage = head;
        m_CurrentPage.store(head, std::memory_order_release);
        m_DefaultPageSize = sizeBytes;
        m_TlTotalAllocated = 0;
        m_TlAllocCount = 0;
        m_TotalCapacity.store(sizeBytes, std::memory_order_relaxed);
        m_TotalAllocated.store(0, std::memory_order_relaxed);
        m_AllocCount.store(0, std::memory_order_relaxed);
        m_OverflowPageCount.store(0, std::memory_order_relaxed);
        m_Owned = true;
    }

    void LinearAllocator::Shutdown() {
        std::lock_guard<std::mutex> lock(m_PageMutex);
        Page* page = m_HeadPage;
        while (page) {
            Page* next = page->next.load(std::memory_order_relaxed);
            if (page->original && m_Owned) {
                std::free(page->original);
            }
            delete page;
            page = next;
        }
        m_HeadPage = nullptr;
        m_TlCurrentPage = nullptr;
        m_CurrentPage.store(nullptr, std::memory_order_relaxed);
        m_DefaultPageSize = 0;
        m_TlTotalAllocated = 0;
        m_TlAllocCount = 0;
        m_TotalCapacity.store(0, std::memory_order_relaxed);
        m_TotalAllocated.store(0, std::memory_order_relaxed);
        m_AllocCount.store(0, std::memory_order_relaxed);
        m_OverflowPageCount.store(0, std::memory_order_relaxed);
    }

    void* LinearAllocator::Allocate(size_t size, size_t alignment) {
        if (size == 0) return nullptr;
        if (alignment == 0) alignment = 1;
        if ((alignment & (alignment - 1)) != 0) return nullptr;

        // Fast path: zero atomics / zero CAS for thread-local arenas.
        if (m_ThreadLocal) {
            Page* current = m_TlCurrentPage;
            if (!current) return nullptr;
            if (void* ptr = TryAllocateFromPage(current, size, alignment)) {
                m_TlTotalAllocated += size;
                ++m_TlAllocCount;
                return ptr;
            }
        } else {
            Page* current = m_CurrentPage.load(std::memory_order_acquire);
            if (!current) return nullptr;
            if (void* ptr = TryAllocateFromPage(current, size, alignment)) {
                m_TotalAllocated.fetch_add(size, std::memory_order_relaxed);
                m_AllocCount.fetch_add(1, std::memory_order_relaxed);
                return ptr;
            }
        }

        if (!m_AllowChaining) {
            ENG_CORE_WARN("LinearAllocator: Out of memory ({} / {} bytes, {} allocs)",
                GetAllocated(),
                m_TotalCapacity.load(std::memory_order_relaxed),
                GetAllocationCount());
            return nullptr;
        }

        std::lock_guard<std::mutex> lock(m_PageMutex);
        Page* page = m_ThreadLocal ? m_TlCurrentPage : m_CurrentPage.load(std::memory_order_relaxed);
        if (!page) return nullptr;

        auto recordAlloc = [this, size]() {
            if (m_ThreadLocal) {
                m_TlTotalAllocated += size;
                ++m_TlAllocCount;
            } else {
                m_TotalAllocated.fetch_add(size, std::memory_order_relaxed);
                m_AllocCount.fetch_add(1, std::memory_order_relaxed);
            }
        };

        if (void* ptr = TryAllocateFromPage(page, size, alignment)) {
            recordAlloc();
            return ptr;
        }

        Page* tail = page;
        while (Page* next = tail->next.load(std::memory_order_relaxed)) {
            tail = next;
            if (void* ptr = TryAllocateFromPage(tail, size, alignment)) {
                m_TlCurrentPage = tail;
                m_CurrentPage.store(tail, std::memory_order_release);
                recordAlloc();
                return ptr;
            }
        }

        const size_t minRequired = (size > std::numeric_limits<size_t>::max() - alignment) ? size : size + alignment;
        const size_t newPageSize = std::max(m_DefaultPageSize, minRequired);
        Page* newPage = AllocatePage(newPageSize);
        if (!newPage) {
            ENG_CORE_WARN("LinearAllocator: Failed to chain overflow page ({} bytes requested)", newPageSize);
            return nullptr;
        }

        void* ptr = TryAllocateFromPage(newPage, size, alignment);
        if (!ptr) {
            if (newPage->original) std::free(newPage->original);
            delete newPage;
            return nullptr;
        }

        tail->next.store(newPage, std::memory_order_release);
        m_TlCurrentPage = newPage;
        m_CurrentPage.store(newPage, std::memory_order_release);
        m_TotalCapacity.fetch_add(newPageSize, std::memory_order_relaxed);
        m_OverflowPageCount.fetch_add(1, std::memory_order_relaxed);
        recordAlloc();

        ENG_CORE_WARN("LinearAllocator: Chained overflow page #{} (+{} KB, total capacity {} KB)",
            m_OverflowPageCount.load(std::memory_order_relaxed),
            newPageSize / 1024,
            m_TotalCapacity.load(std::memory_order_relaxed) / 1024);
        return ptr;
    }

    void LinearAllocator::Reset() {
        std::lock_guard<std::mutex> lock(m_PageMutex);
        Page* page = m_HeadPage;
        while (page) {
            page->tlOffset = 0;
            page->offset.store(0, std::memory_order_relaxed);
            page = page->next.load(std::memory_order_relaxed);
        }
        m_TlCurrentPage = m_HeadPage;
        m_CurrentPage.store(m_HeadPage, std::memory_order_release);
        m_TlTotalAllocated = 0;
        m_TlAllocCount = 0;
        m_TotalAllocated.store(0, std::memory_order_relaxed);
        m_AllocCount.store(0, std::memory_order_relaxed);
    }
    // ═══════════════════════════════════════════════════════════════
    //  FrameAlloc (global N-buffered per-frame ring, thread-local arenas)
    // ═══════════════════════════════════════════════════════════════

    std::atomic<bool> FrameAlloc::s_Initialized{ false };
    size_t FrameAlloc::s_DefaultCapacity = 0;
    std::atomic<size_t> FrameAlloc::s_RingCount{ FrameAlloc::kDefaultFrameRings };
    std::atomic<uint64_t> FrameAlloc::s_FrameIndex{ 1 };
    std::atomic<size_t> FrameAlloc::s_ActiveRingSlot{ 0 };
    std::vector<LinearAllocator*> FrameAlloc::s_AllArenas;
    std::vector<LinearAllocator*> FrameAlloc::s_SlotArenas[FrameAlloc::kMaxFrameRings];
    std::mutex FrameAlloc::s_ArenasMutex;
    static std::atomic<uint64_t> s_FrameAllocEpoch{ 1 };
    static std::atomic<int64_t> s_ActiveFrameTasks{ 0 };
    static std::atomic<int64_t> s_SlotActiveTasks[FrameAlloc::kMaxFrameRings]{};
    static std::atomic<size_t> s_LastFrameUsedBytes{ 0 };
    static std::atomic<size_t> s_PeakUsedBytes{ 0 };
    static std::mutex s_FrameTaskMutex;
    static std::condition_variable s_FrameTaskCv;
    static std::function<void()> s_PreNewFrameCallback = nullptr;
    static std::mutex s_PreNewFrameMutex;
    static thread_local size_t t_TaskSlotStack[16]{};
    static thread_local uint32_t t_TaskSlotDepth = 0;

    struct ThreadArena {
        LinearAllocator arenas[FrameAlloc::kMaxFrameRings];
        uint64_t epoch[FrameAlloc::kMaxFrameRings]{};
        uint64_t frameIndex[FrameAlloc::kMaxFrameRings]{};

        ~ThreadArena() {
            if (FrameAlloc::IsInitialized()) {
                for (size_t s = 0; s < FrameAlloc::kMaxFrameRings; ++s) {
                    if (epoch[s] != 0) {
                        FrameAlloc::UnregisterArena(&arenas[s]);
                    }
                }
            }
        }

        LinearAllocator& EnsureInit(size_t slot, size_t capacity, uint64_t currentEpoch, uint64_t currentFrame, bool resetOnFrameChange = true) {
            if (slot >= FrameAlloc::kMaxFrameRings) slot = 0;
            if (epoch[slot] != currentEpoch) {
                if (epoch[slot] != 0 && FrameAlloc::IsInitialized()) {
                    arenas[slot].Shutdown();
                    FrameAlloc::UnregisterArena(&arenas[slot]);
                }
                arenas[slot].Init(capacity, true);
                arenas[slot].SetThreadLocal(true);
                epoch[slot] = currentEpoch;
                frameIndex[slot] = currentFrame;
                FrameAlloc::RegisterArena(&arenas[slot], slot);
            } else if (resetOnFrameChange && frameIndex[slot] != currentFrame) {
                frameIndex[slot] = currentFrame;
                arenas[slot].Reset();
            }
            return arenas[slot];
        }
    };

    static thread_local ThreadArena t_ThreadArena;

    void FrameAlloc::RegisterArena(LinearAllocator* arena, size_t slot) {
        if (!arena || slot >= kMaxFrameRings) return;
        std::lock_guard<std::mutex> lock(s_ArenasMutex);
        s_AllArenas.push_back(arena);
        s_SlotArenas[slot].push_back(arena);
    }

    void FrameAlloc::UnregisterArena(LinearAllocator* arena) {
        if (!s_Initialized.load(std::memory_order_acquire)) return;
        std::lock_guard<std::mutex> lock(s_ArenasMutex);
        for (auto it = s_AllArenas.begin(); it != s_AllArenas.end(); ++it) {
            if (*it == arena) {
                s_AllArenas.erase(it);
                break;
            }
        }
        for (size_t s = 0; s < kMaxFrameRings; ++s) {
            auto& vec = s_SlotArenas[s];
            for (auto it = vec.begin(); it != vec.end(); ++it) {
                if (*it == arena) {
                    vec.erase(it);
                    break;
                }
            }
        }
    }

    void FrameAlloc::SetPreNewFrameCallback(PreNewFrameCallback callback) {
        std::lock_guard<std::mutex> lock(s_PreNewFrameMutex);
        s_PreNewFrameCallback = std::move(callback);
    }

    void FrameAlloc::BeginFrameTask() {
        const size_t slot = s_ActiveRingSlot.load(std::memory_order_acquire) % kMaxFrameRings;
        if (t_TaskSlotDepth < 16) {
            t_TaskSlotStack[t_TaskSlotDepth] = slot;
        }
        ++t_TaskSlotDepth;
        s_SlotActiveTasks[slot].fetch_add(1, std::memory_order_relaxed);
        s_ActiveFrameTasks.fetch_add(1, std::memory_order_relaxed);
    }

    void FrameAlloc::EndFrameTask() {
        size_t slot = 0;
        if (t_TaskSlotDepth > 0) {
            --t_TaskSlotDepth;
            slot = (t_TaskSlotDepth < 16) ? t_TaskSlotStack[t_TaskSlotDepth] : (s_ActiveRingSlot.load(std::memory_order_acquire) % kMaxFrameRings);
        }
        const int64_t slotPrev = s_SlotActiveTasks[slot].fetch_sub(1, std::memory_order_acq_rel);
        const int64_t totalPrev = s_ActiveFrameTasks.fetch_sub(1, std::memory_order_acq_rel);
        if (slotPrev <= 1 || totalPrev <= 1) {
            std::lock_guard<std::mutex> lock(s_FrameTaskMutex);
            s_FrameTaskCv.notify_all();
        }
    }

    size_t FrameAlloc::GetActiveFrameTaskCount() {
        const int64_t count = s_ActiveFrameTasks.load(std::memory_order_relaxed);
        return count > 0 ? static_cast<size_t>(count) : 0;
    }

    void FrameAlloc::WaitForFrameTasks() {
        if (s_ActiveFrameTasks.load(std::memory_order_acquire) > 0) {
            std::unique_lock<std::mutex> lock(s_FrameTaskMutex);
            s_FrameTaskCv.wait(lock, []() {
                return s_ActiveFrameTasks.load(std::memory_order_acquire) <= 0;
            });
        }
    }

    void FrameAlloc::WaitForSlot(size_t slot) {
        slot %= kMaxFrameRings;
        if (s_SlotActiveTasks[slot].load(std::memory_order_acquire) > 0) {
            std::unique_lock<std::mutex> lock(s_FrameTaskMutex);
            s_FrameTaskCv.wait(lock, [slot]() {
                return s_SlotActiveTasks[slot].load(std::memory_order_acquire) <= 0;
            });
        }
    }

    void FrameAlloc::Init(size_t sizeBytes, size_t ringCount) {
        std::lock_guard<std::mutex> lock(s_ArenasMutex);
        if (!s_Initialized.load(std::memory_order_acquire)) {
            const size_t clampedRings = std::clamp<size_t>(ringCount, 1, kMaxFrameRings);
            s_DefaultCapacity = sizeBytes;
            s_RingCount.store(clampedRings, std::memory_order_relaxed);
            s_ActiveRingSlot.store(0, std::memory_order_relaxed);
            for (size_t s = 0; s < kMaxFrameRings; ++s) {
                s_SlotActiveTasks[s].store(0, std::memory_order_relaxed);
            }
            s_Initialized.store(true, std::memory_order_release);
            s_FrameAllocEpoch.fetch_add(1, std::memory_order_relaxed);
            ENG_CORE_INFO("FrameAlloc initialized: {} MB x {} ring buffer(s)", sizeBytes / (1024 * 1024), clampedRings);
        }
    }

    void FrameAlloc::Shutdown() {
        WaitForFrameTasks();
        {
            std::lock_guard<std::mutex> lock(s_PreNewFrameMutex);
            s_PreNewFrameCallback = nullptr;
        }
        std::lock_guard<std::mutex> lock(s_ArenasMutex);
        for (auto* arena : s_AllArenas) {
            if (arena) arena->Shutdown();
        }
        s_AllArenas.clear();
        for (size_t s = 0; s < kMaxFrameRings; ++s) {
            s_SlotArenas[s].clear();
        }
        s_Initialized.store(false, std::memory_order_release);
        s_DefaultCapacity = 0;
        s_LastFrameUsedBytes.store(0, std::memory_order_relaxed);
        s_PeakUsedBytes.store(0, std::memory_order_relaxed);
        s_ActiveRingSlot.store(0, std::memory_order_relaxed);
    }

    uint64_t FrameAlloc::GetFrameIndex() {
        return s_FrameIndex.load(std::memory_order_relaxed);
    }

    size_t FrameAlloc::GetRingCount() {
        return s_RingCount.load(std::memory_order_relaxed);
    }

    size_t FrameAlloc::GetCurrentRingSlot() {
        return s_ActiveRingSlot.load(std::memory_order_acquire);
    }

    size_t FrameAlloc::GetFrameSlotIndex(uint64_t frameIndex) {
        const size_t rc = s_RingCount.load(std::memory_order_relaxed);
        return rc > 0 ? static_cast<size_t>((frameIndex > 0 ? frameIndex - 1 : 0) % rc) : 0;
    }

    FrameAlloc::Stats FrameAlloc::GetStats() {
        Stats out{};
        out.RingCount = s_RingCount.load(std::memory_order_relaxed);
        out.LastFrameUsedBytes = s_LastFrameUsedBytes.load(std::memory_order_relaxed);
        out.PeakUsedBytes = s_PeakUsedBytes.load(std::memory_order_relaxed);

        std::lock_guard<std::mutex> lock(s_ArenasMutex);
        size_t activeUsed = 0;
        const size_t activeSlot = s_ActiveRingSlot.load(std::memory_order_relaxed) % kMaxFrameRings;
        for (auto* arena : s_SlotArenas[activeSlot]) {
            if (arena) activeUsed += arena->GetAllocated();
        }
        if (activeUsed > out.LastFrameUsedBytes) {
            out.LastFrameUsedBytes = activeUsed;
        }
        if (activeUsed > out.PeakUsedBytes) {
            out.PeakUsedBytes = activeUsed;
            s_PeakUsedBytes.store(activeUsed, std::memory_order_relaxed);
        }
        out.ActiveArenaCount = s_AllArenas.size();
        for (auto* arena : s_AllArenas) {
            if (arena) {
                out.TotalCapacityBytes += arena->GetCapacity();
                out.OverflowPageCount += arena->GetOverflowPageCount();
            }
        }
        return out;
    }

    void FrameAlloc::ResetPeak() {
        s_PeakUsedBytes.store(0, std::memory_order_relaxed);
    }

    void FrameAlloc::AdvanceFrame() {
        const size_t rc = s_RingCount.load(std::memory_order_relaxed);
        const size_t nextSlot = (s_ActiveRingSlot.load(std::memory_order_relaxed) + 1) % rc;
        // Wait ONLY on tasks using the oldest slot being recycled (Frame N - ringCount),
        // allowing Frame N-1 to keep executing concurrently on Render Thread / workers.
        WaitForSlot(nextSlot);
        s_ActiveRingSlot.store(nextSlot, std::memory_order_release);
        s_FrameIndex.fetch_add(1, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(s_ArenasMutex);
        size_t slotUsed = 0;
        for (auto* arena : s_SlotArenas[nextSlot]) {
            if (arena) {
                slotUsed += arena->GetAllocated();
                arena->Reset();
            }
        }
        s_LastFrameUsedBytes.store(slotUsed, std::memory_order_relaxed);
        size_t prevPeak = s_PeakUsedBytes.load(std::memory_order_relaxed);
        while (slotUsed > prevPeak && !s_PeakUsedBytes.compare_exchange_weak(prevPeak, slotUsed, std::memory_order_relaxed)) {}
    }

    void FrameAlloc::NewFrame() {
        std::function<void()> callback;
        {
            std::lock_guard<std::mutex> lock(s_PreNewFrameMutex);
            callback = s_PreNewFrameCallback;
        }
        if (callback) {
            callback();
        }

        WaitForFrameTasks();
        const size_t rc = s_RingCount.load(std::memory_order_relaxed);
        const size_t nextSlot = (s_ActiveRingSlot.load(std::memory_order_relaxed) + 1) % rc;
        s_ActiveRingSlot.store(nextSlot, std::memory_order_release);
        s_FrameIndex.fetch_add(1, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(s_ArenasMutex);
        size_t slotUsed = 0;
        for (auto* arena : s_SlotArenas[nextSlot]) {
            if (arena) {
                slotUsed += arena->GetAllocated();
                arena->Reset();
            }
        }
        s_LastFrameUsedBytes.store(slotUsed, std::memory_order_relaxed);
        size_t prevPeak = s_PeakUsedBytes.load(std::memory_order_relaxed);
        while (slotUsed > prevPeak && !s_PeakUsedBytes.compare_exchange_weak(prevPeak, slotUsed, std::memory_order_relaxed)) {}
    }

    void* FrameAlloc::Alloc(size_t size, size_t alignment) {
        if (!s_Initialized.load(std::memory_order_acquire)) return nullptr;
        const size_t slot = s_ActiveRingSlot.load(std::memory_order_acquire);
        return t_ThreadArena.EnsureInit(
            slot,
            s_DefaultCapacity,
            s_FrameAllocEpoch.load(std::memory_order_acquire),
            s_FrameIndex.load(std::memory_order_acquire)).Allocate(size, alignment);
    }

    LinearAllocator& FrameAlloc::GetArena() {
        if (!s_Initialized.load(std::memory_order_acquire)) {
            ENG_CORE_ERROR("FrameAlloc: GetArena() called before Init()!");
            static LinearAllocator s_NullArena(0);
            return s_NullArena;
        }
        const size_t slot = s_ActiveRingSlot.load(std::memory_order_acquire);
        return t_ThreadArena.EnsureInit(
            slot,
            s_DefaultCapacity,
            s_FrameAllocEpoch.load(std::memory_order_acquire),
            s_FrameIndex.load(std::memory_order_acquire));
    }

    LinearAllocator& FrameAlloc::GetArenaForSlot(size_t slot) {
        if (!s_Initialized.load(std::memory_order_acquire)) {
            ENG_CORE_ERROR("FrameAlloc: GetArenaForSlot() called before Init()!");
            static LinearAllocator s_NullArena(0);
            return s_NullArena;
        }
        const size_t rc = s_RingCount.load(std::memory_order_relaxed);
        const size_t safeSlot = slot % (rc > 0 ? rc : 1);
        return t_ThreadArena.EnsureInit(
            safeSlot,
            s_DefaultCapacity,
            s_FrameAllocEpoch.load(std::memory_order_acquire),
            s_FrameIndex.load(std::memory_order_acquire),
            /*resetOnFrameChange=*/false);
    }
    // ═══════════════════════════════════════════════════════════════
    //  ScopedFrameArena
    // ═══════════════════════════════════════════════════════════════

    ScopedFrameArena::ScopedFrameArena() {
        m_ScopeFrameIndex = FrameAlloc::GetFrameIndex();
        m_StartAllocated = FrameAlloc::GetArena().GetAllocated();
    }

    ScopedFrameArena::~ScopedFrameArena() {
#if defined(ENG_DEBUG) || defined(_DEBUG)
        uint64_t currentFrame = FrameAlloc::GetFrameIndex();
        ENG_ENSURE(currentFrame == m_ScopeFrameIndex,
                   "ScopedFrameArena lifetime violation: Scope outlived frame boundary! FrameAlloc::NewFrame() was called during ScopedFrameArena lifetime!");
#endif
    }

    size_t ScopedFrameArena::GetAllocatedBytes() const {
        size_t current = FrameAlloc::GetArena().GetAllocated();
        return current >= m_StartAllocated ? current - m_StartAllocated : current;
    }

    ScopedFrameTask::ScopedFrameTask() {
        FrameAlloc::BeginFrameTask();
    }

    ScopedFrameTask::~ScopedFrameTask() {
        FrameAlloc::EndFrameTask();
    }

}
