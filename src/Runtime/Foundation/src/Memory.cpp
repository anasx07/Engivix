#include "Engivix/Core/Memory.h"
#include "Engivix/Core/Log.h"
#include <cstdlib>
#include <cstring>
#include <thread>
#include <condition_variable>
#include <limits>

namespace Engivix {

    // ═══════════════════════════════════════════════════════════════
    //  LinearAllocator
    // ═══════════════════════════════════════════════════════════════

    LinearAllocator::LinearAllocator() {}

    LinearAllocator::LinearAllocator(size_t sizeBytes) {
        Init(sizeBytes);
    }

    LinearAllocator::~LinearAllocator() {
        Shutdown();
    }

    void LinearAllocator::Init(size_t sizeBytes) {
        Shutdown();
        // Over-allocate so we can align the buffer to kSimdAlign64.
        // We need to store the original raw pointer for freeing.
        constexpr size_t kMaxAlign = kSimdAlign64;
        void* raw = std::malloc(sizeBytes + kMaxAlign);
        if (!raw) {
            ENG_CORE_ERROR("LinearAllocator: Failed to allocate {} bytes", sizeBytes);
            return;
        }
        // Align to 64-byte boundary for AVX-512 safety
        uintptr_t aligned = (reinterpret_cast<uintptr_t>(raw) + kMaxAlign - 1) & ~(kMaxAlign - 1);
        m_Buffer = reinterpret_cast<char*>(aligned);
        m_Original = raw;  // store for free()
        m_Capacity = sizeBytes;
        m_Offset.store(0, std::memory_order_relaxed);
        m_AllocCount.store(0, std::memory_order_relaxed);
        m_Owned = true;
    }

    void LinearAllocator::Shutdown() {
        if (m_Original && m_Owned) {
            std::free(m_Original);
        }
        m_Buffer    = nullptr;
        m_Original  = nullptr;
        m_Capacity  = 0;
        m_Offset.store(0, std::memory_order_relaxed);
        m_AllocCount.store(0, std::memory_order_relaxed);
    }

    void* LinearAllocator::Allocate(size_t size, size_t alignment) {
        if (!m_Buffer || size == 0 || size > m_Capacity) return nullptr;
        if (alignment == 0) alignment = 1;
        if ((alignment & (alignment - 1)) != 0) return nullptr;
        if (alignment > m_Capacity) return nullptr;

        size_t currentOffset = m_Offset.load(std::memory_order_relaxed);
        size_t aligned = 0;
        size_t nextOffset = 0;

        do {
            const uintptr_t baseAddress = reinterpret_cast<uintptr_t>(m_Buffer);
            if (currentOffset > std::numeric_limits<size_t>::max() - baseAddress ||
                baseAddress + currentOffset > std::numeric_limits<uintptr_t>::max() - (alignment - 1)) {
                return nullptr;
            }
            const uintptr_t currentAddress = baseAddress + currentOffset;
            const uintptr_t alignedAddress = (currentAddress + alignment - 1) & ~(static_cast<uintptr_t>(alignment) - 1);
            aligned = static_cast<size_t>(alignedAddress - baseAddress);
            if (aligned > m_Capacity || size > m_Capacity - aligned) {
                ENG_CORE_WARN("LinearAllocator: Out of memory ({} / {} bytes, {} allocs)",
                    currentOffset, m_Capacity, m_AllocCount.load(std::memory_order_relaxed));
                return nullptr;
            }
            nextOffset = aligned + size;
        } while (!m_Offset.compare_exchange_weak(currentOffset, nextOffset, std::memory_order_relaxed));

        void* ptr = m_Buffer + aligned;
        m_AllocCount.fetch_add(1, std::memory_order_relaxed);
        return ptr;
    }

    void LinearAllocator::Reset() {
        m_Offset.store(0, std::memory_order_relaxed);
        m_AllocCount.store(0, std::memory_order_relaxed);
    }

    // ═══════════════════════════════════════════════════════════════
    //  FrameAlloc (global per-frame arena, thread-safe via thread-local arenas)
    // ═══════════════════════════════════════════════════════════════

    std::atomic<bool> FrameAlloc::s_Initialized{ false };
    size_t FrameAlloc::s_DefaultCapacity = 0;
    std::atomic<uint64_t> FrameAlloc::s_FrameIndex{ 1 };
    std::vector<LinearAllocator*> FrameAlloc::s_AllArenas;
    std::mutex FrameAlloc::s_ArenasMutex;
    static std::atomic<uint64_t> s_FrameAllocEpoch{ 1 };
    static std::atomic<int64_t> s_ActiveFrameTasks{ 0 };
    static std::mutex s_FrameTaskMutex;
    static std::condition_variable s_FrameTaskCv;
    static std::function<void()> s_PreNewFrameCallback = nullptr;
    static std::mutex s_PreNewFrameMutex;

    struct ThreadArena {
        LinearAllocator arena;
        uint64_t epoch = 0;
        uint64_t frameIndex = 0;

        ~ThreadArena() {
            if (epoch != 0 && FrameAlloc::IsInitialized()) {
                FrameAlloc::UnregisterArena(&arena);
            }
        }

        void EnsureInit(size_t capacity, uint64_t currentEpoch, uint64_t currentFrame) {
            if (epoch != currentEpoch) {
                if (epoch != 0 && FrameAlloc::IsInitialized()) {
                    arena.Shutdown();
                    FrameAlloc::UnregisterArena(&arena);
                }
                arena.Init(capacity);
                epoch = currentEpoch;
                frameIndex = currentFrame;
                FrameAlloc::RegisterArena(&arena);
            } else if (frameIndex != currentFrame) {
                frameIndex = currentFrame;
                arena.Reset();
            }
        }
    };

    static thread_local ThreadArena t_ThreadArena;

    void FrameAlloc::RegisterArena(LinearAllocator* arena) {
        std::lock_guard<std::mutex> lock(s_ArenasMutex);
        s_AllArenas.push_back(arena);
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
    }

    void FrameAlloc::SetPreNewFrameCallback(PreNewFrameCallback callback) {
        std::lock_guard<std::mutex> lock(s_PreNewFrameMutex);
        s_PreNewFrameCallback = std::move(callback);
    }

    void FrameAlloc::BeginFrameTask() {
        s_ActiveFrameTasks.fetch_add(1, std::memory_order_relaxed);
    }

    void FrameAlloc::EndFrameTask() {
        if (s_ActiveFrameTasks.fetch_sub(1, std::memory_order_acq_rel) <= 1) {
            std::lock_guard<std::mutex> lock(s_FrameTaskMutex);
            s_FrameTaskCv.notify_all();
        }
    }

    size_t FrameAlloc::GetActiveFrameTaskCount() {
        int64_t count = s_ActiveFrameTasks.load(std::memory_order_relaxed);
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

    void FrameAlloc::Init(size_t sizeBytes) {
        std::lock_guard<std::mutex> lock(s_ArenasMutex);
        if (!s_Initialized.load(std::memory_order_acquire)) {
            s_DefaultCapacity = sizeBytes;
            s_Initialized.store(true, std::memory_order_release);
            s_FrameAllocEpoch.fetch_add(1, std::memory_order_relaxed);
            ENG_CORE_INFO("FrameAlloc initialized: {} MB", sizeBytes / (1024 * 1024));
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
        s_Initialized.store(false, std::memory_order_release);
        s_DefaultCapacity = 0;
    }

    uint64_t FrameAlloc::GetFrameIndex() {
        return s_FrameIndex.load(std::memory_order_relaxed);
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
        s_FrameIndex.fetch_add(1, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(s_ArenasMutex);
        for (auto* arena : s_AllArenas) {
            if (arena) arena->Reset();
        }
    }

    void* FrameAlloc::Alloc(size_t size, size_t alignment) {
        if (!s_Initialized.load(std::memory_order_acquire)) return nullptr;
        t_ThreadArena.EnsureInit(s_DefaultCapacity, s_FrameAllocEpoch.load(std::memory_order_acquire), s_FrameIndex.load(std::memory_order_acquire));
        return t_ThreadArena.arena.Allocate(size, alignment);
    }

    LinearAllocator& FrameAlloc::GetArena() {
        if (!s_Initialized.load(std::memory_order_acquire)) {
            ENG_CORE_ERROR("FrameAlloc: GetArena() called before Init()!");
            static LinearAllocator s_NullArena(0);
            return s_NullArena;
        }
        t_ThreadArena.EnsureInit(s_DefaultCapacity, s_FrameAllocEpoch.load(std::memory_order_acquire), s_FrameIndex.load(std::memory_order_acquire));
        return t_ThreadArena.arena;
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
