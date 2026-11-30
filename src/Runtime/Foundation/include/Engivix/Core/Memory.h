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
        explicit LinearAllocator(size_t sizeBytes);
        ~LinearAllocator();

        LinearAllocator(const LinearAllocator&) = delete;
        LinearAllocator& operator=(const LinearAllocator&) = delete;

        void Init(size_t sizeBytes);
        void Shutdown();

        void* Allocate(size_t size, size_t alignment = alignof(std::max_align_t));
        void Reset(); // Rewind to start (keeps buffer allocated)

        size_t GetAllocated() const { return m_Offset; }
        size_t GetCapacity() const { return m_Capacity; }
        size_t GetAllocationCount() const { return m_AllocCount; }

        template<typename T, typename... Args>
        T* New(Args&&... args) {
            void* mem = Allocate(sizeof(T), alignof(T));
            if (!mem) return nullptr;
            return ::new (mem) T(std::forward<Args>(args)...);
        }

    private:
        char* m_Buffer = nullptr;
        void* m_Original = nullptr; // raw pointer from std::malloc (possibly unaligned)
        size_t m_Capacity = 0;
        std::atomic<size_t> m_Offset{ 0 };
        std::atomic<size_t> m_AllocCount{ 0 };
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
        using PreNewFrameCallback = std::function<void()>;
        static void SetPreNewFrameCallback(PreNewFrameCallback callback);

        // Frame task synchronization
        static void BeginFrameTask();
        static void EndFrameTask();
        static void WaitForFrameTasks();
        static size_t GetActiveFrameTaskCount();

        static void Init(size_t sizeBytes);
        static void Shutdown();
        static void NewFrame(); // Called at start of each frame
        static uint64_t GetFrameIndex(); // Returns current frame counter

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

        // Returns a reference to the internal arena (NOT mutex-guarded).
        // Only safe from single-threaded contexts or with external sync.
        static LinearAllocator& GetArena();

    public:
        static void RegisterArena(LinearAllocator* arena);
        static void UnregisterArena(LinearAllocator* arena);

    private:
        static std::atomic<bool> s_Initialized;
        static size_t s_DefaultCapacity;
        static std::atomic<uint64_t> s_FrameIndex;
        static std::vector<LinearAllocator*> s_AllArenas;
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

}

// Ensure <mutex> is included after the namespace to avoid ordering issues
#include <mutex>
