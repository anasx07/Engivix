#pragma once
#include "Engivix/Core.h"
#include <cstdint>
#include <cstddef>
#include <cassert>
#include <new>
#include <type_traits>
#include <limits>
#include <memory>
#include <algorithm>
#include <utility>
#include <atomic>
#include <vector>
#include <string>
#include <functional>
#include <mutex>

namespace Engivix {

    // ──────────────────────────────────────────────────────────────
    //  SIMD alignment constants
    // ──────────────────────────────────────────────────────────────
    inline constexpr size_t kSimdAlign32 = 32; // AVX
    inline constexpr size_t kSimdAlign64 = 64; // AVX-512

    // ──────────────────────────────────────────────────────────────
    //  Forward declarations
    // ──────────────────────────────────────────────────────────────
    class FrameAlloc;

    // ──────────────────────────────────────────────────────────────
    //  LinearAllocator — bump-pointer arena, reset each frame.
    //  Thread-safe: NO. One-per-thread or external sync required.
    // ──────────────────────────────────────────────────────────────

    class ENG_FOUNDATION_API LinearAllocator {
    public:
        LinearAllocator();
        explicit LinearAllocator(size_t sizeBytes, bool allowChaining = false);
        ~LinearAllocator();

        LinearAllocator(const LinearAllocator&) = delete;
        LinearAllocator& operator=(const LinearAllocator&) = delete;

        void Init(size_t sizeBytes, bool allowChaining = false);
        void Shutdown();

        void SetAllowChaining(bool allow) { m_AllowChaining = allow; }
        bool IsChainingAllowed() const { return m_AllowChaining; }
        // Enables zero-atomic, zero-CAS bump-pointer fast path for strictly single-thread-owned arenas.
        void SetThreadLocal(bool threadLocal) { m_ThreadLocal = threadLocal; }
        bool IsThreadLocal() const { return m_ThreadLocal; }

        void* Allocate(size_t size, size_t alignment = alignof(std::max_align_t));
        void Reset(); // Rewind all pages to start (keeps overflow pages allocated & warm)

        size_t GetAllocated() const { return m_ThreadLocal ? m_TlTotalAllocated : m_TotalAllocated.load(std::memory_order_relaxed); }
        size_t GetCapacity() const { return m_TotalCapacity.load(std::memory_order_relaxed); }
        size_t GetAllocationCount() const { return m_ThreadLocal ? m_TlAllocCount : m_AllocCount.load(std::memory_order_relaxed); }
        size_t GetOverflowPageCount() const { return m_OverflowPageCount.load(std::memory_order_relaxed); }

        template<typename T, typename... Args>
        T* New(Args&&... args) {
            void* mem = Allocate(sizeof(T), alignof(T));
            if (!mem) return nullptr;
            return ::new (mem) T(std::forward<Args>(args)...);
        }

    private:
        struct Page {
            char* buffer = nullptr;
            void* original = nullptr;
            size_t capacity = 0;
            size_t tlOffset = 0; // Non-atomic offset for thread-local fast path
            std::atomic<size_t> offset{ 0 };
            std::atomic<Page*> next{ nullptr };
        };

        Page* AllocatePage(size_t sizeBytes);
        void* TryAllocateFromPage(Page* page, size_t size, size_t alignment);

        Page* m_HeadPage = nullptr;
        Page* m_TlCurrentPage = nullptr; // Non-atomic active page for thread-local fast path
        std::atomic<Page*> m_CurrentPage{ nullptr };
        size_t m_DefaultPageSize = 0;
        size_t m_TlTotalAllocated = 0;
        size_t m_TlAllocCount = 0;
        std::atomic<size_t> m_TotalCapacity{ 0 };
        std::atomic<size_t> m_TotalAllocated{ 0 };
        std::atomic<size_t> m_AllocCount{ 0 };
        std::atomic<size_t> m_OverflowPageCount{ 0 };
        std::mutex m_PageMutex;
        bool m_AllowChaining = false;
        bool m_ThreadLocal = false;
        bool m_Owned = true;
    };

    // ──────────────────────────────────────────────────────────────
    //  Global per-frame arena (accessible from anywhere)
    //  Thread-safe: YES (mutex-guarded).
    //  Expected usage: main-thread only; cross-thread safety is
    //  provided by the mutex for infrequent edge cases.
    // ──────────────────────────────────────────────────────────────

    class ENG_FOUNDATION_API FrameAlloc {
    public:
        static constexpr size_t kMaxFrameRings = 3;
        static constexpr size_t kDefaultFrameRings = 2; // Double-buffered N / N+1 ring

        using PreNewFrameCallback = std::function<void()>;
        static void SetPreNewFrameCallback(PreNewFrameCallback callback);

        // Frame task synchronization
        static void BeginFrameTask();
        static void EndFrameTask();
        static void WaitForFrameTasks();
        static void WaitForSlot(size_t slot);
        static size_t GetActiveFrameTaskCount();

        static void Init(size_t sizeBytes, size_t ringCount = kDefaultFrameRings);
        static void Shutdown();

        // Strict frame barrier: flushes pre-new-frame callback & waits for all active
        // frame tasks before advancing the ring and resetting the new slot.
        static void NewFrame();

        // Non-blocking N / N+1 ring advance: waits ONLY for the recycled oldest slot
        // (Frame N - ringCount), leaving Frame N-1 intact for Render Thread / workers.
        static void AdvanceFrame();

        struct Stats {
            size_t LastFrameUsedBytes = 0;
            size_t PeakUsedBytes = 0;
            size_t TotalCapacityBytes = 0;
            size_t ActiveArenaCount = 0;
            size_t OverflowPageCount = 0;
            size_t RingCount = 0;
        };
        static Stats GetStats();
        static void ResetPeak();

        static uint64_t GetFrameIndex(); // Returns current frame counter
        static size_t GetRingCount();
        static size_t GetCurrentRingSlot();
        static size_t GetFrameSlotIndex(uint64_t frameIndex);

        static void* Alloc(size_t size, size_t alignment = alignof(std::max_align_t));

        template<typename T, typename... Args>
        static T* New(Args&&... args) {
            void* mem = Alloc(sizeof(T), alignof(T));
            if (!mem) return nullptr;
            return ::new (mem) T(std::forward<Args>(args)...);
        }

        template<typename T>
        static T* NewArray(size_t count) {
            if (count == 0 || count > std::numeric_limits<size_t>::max() / sizeof(T)) return nullptr;
            T* items = static_cast<T*>(Alloc(sizeof(T) * count, alignof(T)));
            if (!items) return nullptr;
            std::uninitialized_value_construct_n(items, count);
            return items;
        }

        // SIMD-aware allocation helpers (guarantees alignment for AVX/AVX-512).
        static void* SimdAlloc32(size_t size) { return Alloc(size, kSimdAlign32); }
        static void* SimdAlloc64(size_t size) { return Alloc(size, kSimdAlign64); }

        template<typename T, typename... Args>
        static T* SimdNew(Args&&... args) {
            void* mem = Alloc(sizeof(T), kSimdAlign64);
            if (!mem) return nullptr;
            return ::new (mem) T(std::forward<Args>(args)...);
        }

        template<typename T>
        static T* SimdNewArray(size_t count) {
            if (count == 0 || count > std::numeric_limits<size_t>::max() / sizeof(T)) return nullptr;
            T* items = static_cast<T*>(Alloc(sizeof(T) * count, std::max(alignof(T), kSimdAlign64)));
            if (!items) return nullptr;
            std::uninitialized_value_construct_n(items, count);
            return items;
        }

        static bool IsInitialized() { return s_Initialized.load(std::memory_order_acquire); }

        // Returns a reference to the current thread's arena for the active ring slot.
        static LinearAllocator& GetArena();
        static LinearAllocator& GetArenaForSlot(size_t slot);

    public:
        static void RegisterArena(LinearAllocator* arena, size_t slot);
        static void UnregisterArena(LinearAllocator* arena);

    private:
        static std::atomic<bool> s_Initialized;
        static size_t s_DefaultCapacity;
        static std::atomic<size_t> s_RingCount;
        static std::atomic<uint64_t> s_FrameIndex;
        static std::atomic<size_t> s_ActiveRingSlot;
        static std::vector<LinearAllocator*> s_AllArenas;
        static std::vector<LinearAllocator*> s_SlotArenas[kMaxFrameRings];
        static std::mutex s_ArenasMutex;
    };

    // ──────────────────────────────────────────────────────────────
    //  STLAllocator — adapter so std::vector/string use our allocators.
    //
    //  ╔══════════════════════════════════════════════════════════════╗
    //  ║  FOOTGUN: deallocate() is a NO-OP for LinearAllocator.     ║
    //  ║  STL containers using this allocator will never release    ║
    //  ║  memory until the backing arena is Reset() or Shutdown().  ║
    //  ║  Memory usage grows monotonically within a frame.          ║
    //  ║  Only use for frame-temporary data where the container     ║
    //  ║  is cleared/destroyed at frame-end via backing Reset().    ║
    //  ╚══════════════════════════════════════════════════════════════╝
    // ──────────────────────────────────────────────────────────────

    template<typename T, typename BackingAllocator>
    class StlAllocator {
    public:
        using value_type = T;
        using size_type = size_t;
        using difference_type = ptrdiff_t;
        using propagate_on_container_move_assignment = std::true_type;
        using is_frame_allocated = std::true_type;

        template <typename U>
        struct rebind {
            using other = StlAllocator<U, BackingAllocator>;
        };

        BackingAllocator* m_Backing = nullptr;
        uint64_t m_FrameCreatedIndex = 0;

        StlAllocator()
            : m_Backing([]() -> BackingAllocator* {
                  if constexpr (std::is_same_v<BackingAllocator, LinearAllocator>) {
                      return FrameAlloc::IsInitialized() ? &FrameAlloc::GetArena() : nullptr;
                  }
                  return nullptr;
              }()),
              m_FrameCreatedIndex(FrameAlloc::GetFrameIndex()) {}
        explicit StlAllocator(BackingAllocator& backing) : m_Backing(&backing), m_FrameCreatedIndex(FrameAlloc::GetFrameIndex()) {}

        template<typename U>
        StlAllocator(const StlAllocator<U, BackingAllocator>& other) : m_Backing(other.m_Backing), m_FrameCreatedIndex(other.m_FrameCreatedIndex) {}

        T* allocate(size_t n) {
#if defined(ENG_DEBUG) || defined(_DEBUG)
            if (m_Backing) {
                ENG_ENSURE(m_FrameCreatedIndex == FrameAlloc::GetFrameIndex(),
                           "FrameVector/FrameString lifetime error: Container allocated on a previous frame is being reallocated/accessed post-reset!");
            }
#endif
            if (!m_Backing) return static_cast<T*>(::operator new(n * sizeof(T)));
            return static_cast<T*>(m_Backing->Allocate(n * sizeof(T), alignof(T)));
        }

        // FOOTGUN: For LinearAllocator backends this is intentionally a no-op.
        // Memory is reclaimed in bulk via BackingAllocator::Reset() only.
        void deallocate(T* p, size_t) {
#if defined(ENG_DEBUG) || defined(_DEBUG)
            if (m_Backing) {
                ENG_ENSURE(m_FrameCreatedIndex == FrameAlloc::GetFrameIndex(),
                           "FrameVector/FrameString lifetime error: Container allocated on a previous frame is being deallocated post-reset!");
            }
#endif
            if (!m_Backing) { ::operator delete(p); return; }
        }

        template<typename U>
        bool operator==(const StlAllocator<U, BackingAllocator>& other) const { return m_Backing == other.m_Backing; }

        template<typename U>
        bool operator!=(const StlAllocator<U, BackingAllocator>& other) const { return !(*this == other); }
    };

    // ──────────────────────────────────────────────────────────────
    //  SimdAllocator — STL allocator that guarantees SIMD alignment.
    //  Use when storing float/byte data that will be used with SSE,
    //  AVX, or AVX-512 intrinsics (regardless of T's natural alignof).
    // ──────────────────────────────────────────────────────────────

    template<typename T, typename BackingAllocator, size_t SimdAlignment = kSimdAlign64>
    class SimdAlignedAllocator {
    public:
        static_assert(SimdAlignment == kSimdAlign32 || SimdAlignment == kSimdAlign64,
                      "SimdAlignedAllocator only supports 32 or 64 byte alignment");

        using value_type = T;
        using size_type = size_t;
        using difference_type = ptrdiff_t;
        using propagate_on_container_move_assignment = std::true_type;

        template <typename U>
        struct rebind {
            using other = SimdAlignedAllocator<U, BackingAllocator, SimdAlignment>;
        };

        BackingAllocator* m_Backing = nullptr;
        uint64_t m_FrameCreatedIndex = 0;

        SimdAlignedAllocator()
            : m_Backing([]() -> BackingAllocator* {
                  if constexpr (std::is_same_v<BackingAllocator, LinearAllocator>) {
                      return FrameAlloc::IsInitialized() ? &FrameAlloc::GetArena() : nullptr;
                  }
                  return nullptr;
              }()),
              m_FrameCreatedIndex(FrameAlloc::GetFrameIndex()) {}
        explicit SimdAlignedAllocator(BackingAllocator& backing)
            : m_Backing(&backing), m_FrameCreatedIndex(FrameAlloc::GetFrameIndex()) {}

        template<typename U>
        SimdAlignedAllocator(const SimdAlignedAllocator<U, BackingAllocator, SimdAlignment>& other)
            : m_Backing(other.m_Backing), m_FrameCreatedIndex(other.m_FrameCreatedIndex) {}

        T* allocate(size_t n) {
#if defined(ENG_DEBUG) || defined(_DEBUG)
            if (m_Backing) {
                ENG_ENSURE(m_FrameCreatedIndex == FrameAlloc::GetFrameIndex(),
                           "SimdFrameVector/SimdFrameString lifetime error: Container is being reallocated after its frame arena was reset!");
            }
#endif
            if (!m_Backing) return static_cast<T*>(AlignedAlloc(n * sizeof(T), SimdAlignment));
            return static_cast<T*>(m_Backing->Allocate(n * sizeof(T), SimdAlignment));
        }

        void deallocate(T* p, size_t) {
#if defined(ENG_DEBUG) || defined(_DEBUG)
            if (m_Backing) {
                ENG_ENSURE(m_FrameCreatedIndex == FrameAlloc::GetFrameIndex(),
                           "SimdFrameVector/SimdFrameString lifetime error: Container is being deallocated after its frame arena was reset!");
            }
#endif
            if (!m_Backing) AlignedFree(p);
            // For arena allocators, memory is reclaimed in bulk via Reset().
        }

        template<typename U>
        bool operator==(const SimdAlignedAllocator<U, BackingAllocator, SimdAlignment>& other) const { return m_Backing == other.m_Backing; }

        template<typename U>
        bool operator!=(const SimdAlignedAllocator<U, BackingAllocator, SimdAlignment>& other) const { return !(*this == other); }

    private:
        static void* AlignedAlloc(size_t size, size_t alignment) {
        #ifdef _WIN32
            return ::_aligned_malloc(size, alignment);
        #else
            void* ptr = nullptr;
            return ::posix_memalign(&ptr, alignment, size) == 0 ? ptr : nullptr;
        #endif
        }

        static void AlignedFree(void* p) {
        #ifdef _WIN32
            ::_aligned_free(p);
        #else
            ::free(p);
        #endif
        }
    };

    // ──────────────────────────────────────────────────────────────
    //  Convenience type aliases for per-frame STL containers
    //  backed by the global FrameAlloc arena (reset each frame).
    // ──────────────────────────────────────────────────────────────

    template<typename T>
    using FrameVector = std::vector<T, StlAllocator<T, LinearAllocator>>;

    using FrameString = std::basic_string<char, std::char_traits<char>, StlAllocator<char, LinearAllocator>>;

    // SIMD-aligned vectors backed by the frame arena (64-byte aligned by default).
    // Use these for buffers that will be fed to SSE/AVX/AVX-512 intrinsics.
    template<typename T, size_t SimdAlignment = kSimdAlign64>
    using SimdFrameVector = std::vector<T, SimdAlignedAllocator<T, LinearAllocator, SimdAlignment>>;

    template<size_t SimdAlignment = kSimdAlign64>
    using SimdFrameString = std::basic_string<char, std::char_traits<char>, SimdAlignedAllocator<char, LinearAllocator, SimdAlignment>>;

    // ──────────────────────────────────────────────────────────────
    //  ScopedFrameArena — RAII scope validator for frame allocations
    // ──────────────────────────────────────────────────────────────

    class ENG_FOUNDATION_API ScopedFrameArena {
    public:
        ScopedFrameArena();
        ~ScopedFrameArena();

        ScopedFrameArena(const ScopedFrameArena&) = delete;
        ScopedFrameArena& operator=(const ScopedFrameArena&) = delete;

        uint64_t GetScopeFrameIndex() const { return m_ScopeFrameIndex; }
        size_t GetAllocatedBytes() const;

    private:
        uint64_t m_ScopeFrameIndex = 0;
        size_t m_StartAllocated = 0;
    };

    // ──────────────────────────────────────────────────────────────
    //  ScopedFrameTask — RAII frame task guard
    //  Prevents FrameAlloc::NewFrame() from resetting arenas while active.
    // ──────────────────────────────────────────────────────────────

    class ENG_FOUNDATION_API ScopedFrameTask {
    public:
        ScopedFrameTask();
        ~ScopedFrameTask();

        ScopedFrameTask(const ScopedFrameTask&) = delete;
        ScopedFrameTask& operator=(const ScopedFrameTask&) = delete;
    };

    // ──────────────────────────────────────────────────────────────
    //  Static Container Lifetime Type Markers & Trait
    // ──────────────────────────────────────────────────────────────

    template<typename T>
    struct is_frame_container : std::false_type {};

    template<typename T>
    struct is_frame_container<FrameVector<T>> : std::true_type {};

    template<>
    struct is_frame_container<FrameString> : std::true_type {};

    template<typename T, size_t SimdAlignment>
    struct is_frame_container<SimdFrameVector<T, SimdAlignment>> : std::true_type {};

    template<size_t SimdAlignment>
    struct is_frame_container<SimdFrameString<SimdAlignment>> : std::true_type {};

    template<typename T>
    inline constexpr bool is_frame_container_v = is_frame_container<T>::value;

    #define ENG_STATIC_ASSERT_PERSISTENT_TYPE(T, msg) \
        static_assert(!::Engivix::is_frame_container_v<T>, "PERSISTENCE ERROR: " msg " FrameVector/FrameString cannot be stored in long-lived classes!");

    // ──────────────────────────────────────────────────────────────
    //  PoolAllocator<T> — persistent fixed-size slab/free-list pool.
    //  O(1) Alloc/Free, zero fragmentation, retains slabs until
    //  destroyed. Ideal for projectiles, AI nodes, audio voices, and
    //  render proxies that live across multiple frames.
    // ──────────────────────────────────────────────────────────────

    template<typename T, size_t SlabCapacity = 64>
    class PoolAllocator {
    public:
        static_assert(SlabCapacity > 0, "PoolAllocator SlabCapacity must be > 0");

        explicit PoolAllocator(bool allowGrow = true) : m_AllowGrow(allowGrow) {
            AllocateSlab();
        }

        ~PoolAllocator() {
            for (Slab* slab : m_Slabs) {
                delete slab;
            }
            m_Slabs.clear();
            m_FreeList = nullptr;
            m_LiveCount = 0;
        }

        PoolAllocator(const PoolAllocator&) = delete;
        PoolAllocator& operator=(const PoolAllocator&) = delete;

        template<typename... Args>
        T* Alloc(Args&&... args) {
            if (!m_FreeList) {
                if (!m_AllowGrow || !AllocateSlab()) {
                    return nullptr;
                }
            }
            Node* node = m_FreeList;
            m_FreeList = node->next;
            ++m_LiveCount;
            if (m_LiveCount > m_PeakLiveCount) m_PeakLiveCount = m_LiveCount;
            return ::new (node->storage) T(std::forward<Args>(args)...);
        }

        void Free(T* ptr) {
            if (!ptr) return;
            ptr->~T();
            Node* node = reinterpret_cast<Node*>(ptr);
            node->next = m_FreeList;
            m_FreeList = node;
            if (m_LiveCount > 0) --m_LiveCount;
        }

        size_t GetLiveCount() const noexcept { return m_LiveCount; }
        size_t GetPeakLiveCount() const noexcept { return m_PeakLiveCount; }
        size_t GetCapacity() const noexcept { return m_Slabs.size() * SlabCapacity; }
        size_t GetSlabCount() const noexcept { return m_Slabs.size(); }

    private:
        struct alignas(alignof(T) > alignof(void*) ? alignof(T) : alignof(void*)) Node {
            union {
                alignas(T) unsigned char storage[sizeof(T)];
                Node* next;
            };
        };
        static_assert(offsetof(Node, storage) == 0, "Node storage must sit at offset 0 for Free() round-trip");

        struct Slab {
            Node nodes[SlabCapacity]{};
        };

        bool AllocateSlab() {
            Slab* slab = new (std::nothrow) Slab();
            if (!slab) return false;
            for (size_t i = 0; i < SlabCapacity; ++i) {
                slab->nodes[i].next = m_FreeList;
                m_FreeList = &slab->nodes[i];
            }
            m_Slabs.push_back(slab);
            return true;
        }

        std::vector<Slab*> m_Slabs;
        Node* m_FreeList = nullptr;
        size_t m_LiveCount = 0;
        size_t m_PeakLiveCount = 0;
        bool m_AllowGrow = true;
    };

}
