#include <gtest/gtest.h>
#include "Engivix/Core/Memory.h"

namespace Engivix {

    TEST(LinearAllocator, BasicAllocation) {
        LinearAllocator allocator(1024);
        
        void* p1 = allocator.Allocate(100);
        EXPECT_NE(p1, nullptr);
        
        void* p2 = allocator.Allocate(200);
        EXPECT_NE(p2, nullptr);
        EXPECT_GT((char*)p2, (char*)p1);
    }

    TEST(LinearAllocator, Reset) {
        LinearAllocator allocator(1024);
        
        void* p1 = allocator.Allocate(100);
        allocator.Reset();
        void* p3 = allocator.Allocate(50);
        EXPECT_EQ(p3, p1); // After reset, should reuse start of buffer
    }

    TEST(LinearAllocator, OutOfMemory) {
        LinearAllocator allocator(100);
        
        void* p1 = allocator.Allocate(60);
        EXPECT_NE(p1, nullptr);
        
        void* p2 = allocator.Allocate(50);
        EXPECT_EQ(p2, nullptr); // Should fail
    }

    TEST(LinearAllocator, FrameAllocFallback) {
        // Test our safety fallback fix
        LinearAllocator& arena = FrameAlloc::GetArena();
        // Since we haven't called Init(), it should return the fallback (size 0)
        void* p = arena.Allocate(10);
        EXPECT_EQ(p, nullptr);
    }

    TEST(LinearAllocator, SimdAlignment) {
        LinearAllocator allocator(4096);

        void* p32 = allocator.Allocate(64, kSimdAlign32);
        EXPECT_NE(p32, nullptr);
        EXPECT_EQ(reinterpret_cast<uintptr_t>(p32) % kSimdAlign32, 0);

        void* p64 = allocator.Allocate(64, kSimdAlign64);
        EXPECT_NE(p64, nullptr);
        EXPECT_EQ(reinterpret_cast<uintptr_t>(p64) % kSimdAlign64, 0);
    }

    TEST(LinearAllocator, SimdFrameVectorAlignment) {
        // Ensure SimdFrameVector guarantees 64-byte alignment for float data
        FrameAlloc::Init(4096);

        SimdFrameVector<float> vec;
        vec.assign({ 1.0f, 2.0f, 3.0f, 4.0f });
        ASSERT_GE(vec.size(), 4);
        EXPECT_EQ(reinterpret_cast<uintptr_t>(vec.data()) % kSimdAlign64, 0);

        FrameAlloc::Shutdown();
    }

    TEST(LinearAllocator, ChainedOverflowPagesAndWarmReuse) {
        LinearAllocator allocator(256, /*allowChaining=*/true);

        void* p1 = allocator.Allocate(200);
        ASSERT_NE(p1, nullptr);
        EXPECT_EQ(allocator.GetOverflowPageCount(), 0u);

        // Triggers overflow page #1
        void* p2 = allocator.Allocate(200);
        ASSERT_NE(p2, nullptr);
        EXPECT_EQ(allocator.GetOverflowPageCount(), 1u);
        EXPECT_GE(allocator.GetCapacity(), 512u);

        // Oversized single allocation larger than default page size chains a fit-to-size page
        void* pBig = allocator.Allocate(1024, kSimdAlign64);
        ASSERT_NE(pBig, nullptr);
        EXPECT_EQ(reinterpret_cast<uintptr_t>(pBig) % kSimdAlign64, 0u);
        EXPECT_EQ(allocator.GetOverflowPageCount(), 2u);

        // Reset rewinds all pages and keeps overflow pages warm (no extra pages allocated next frame)
        allocator.Reset();
        EXPECT_EQ(allocator.GetAllocated(), 0u);
        EXPECT_EQ(allocator.GetOverflowPageCount(), 2u);

        void* r1 = allocator.Allocate(200);
        void* r2 = allocator.Allocate(200);
        void* rBig = allocator.Allocate(1024, kSimdAlign64);
        EXPECT_EQ(r1, p1);
        EXPECT_EQ(r2, p2);
        EXPECT_EQ(rBig, pBig);
        EXPECT_EQ(allocator.GetOverflowPageCount(), 2u);
    }

    TEST(LinearAllocator, FrameAllocAutoChainsOverflow) {
        FrameAlloc::Init(512);
        void* a = FrameAlloc::Alloc(400);
        void* b = FrameAlloc::Alloc(400);
        EXPECT_NE(a, nullptr);
        EXPECT_NE(b, nullptr);
        EXPECT_GE(FrameAlloc::GetArena().GetOverflowPageCount(), 1u);
        FrameAlloc::Shutdown();
    }

    TEST(LinearAllocator, FrameAllocDoubleBufferedRingPreservesPreviousFrame) {
        FrameAlloc::Init(4096, /*ringCount=*/2);
        EXPECT_EQ(FrameAlloc::GetRingCount(), 2u);

        const size_t slot0 = FrameAlloc::GetCurrentRingSlot();
        uint32_t* f0Data = static_cast<uint32_t*>(FrameAlloc::Alloc(sizeof(uint32_t) * 4));
        ASSERT_NE(f0Data, nullptr);
        f0Data[0] = 0x11223344u;
        f0Data[3] = 0xAABBCCDDu;

        // Advance to Frame N+1: slot0 must stay untouched while slot1 becomes active
        FrameAlloc::AdvanceFrame();
        const size_t slot1 = FrameAlloc::GetCurrentRingSlot();
        EXPECT_NE(slot0, slot1);

        uint32_t* f1Data = static_cast<uint32_t*>(FrameAlloc::Alloc(sizeof(uint32_t) * 4));
        ASSERT_NE(f1Data, nullptr);
        EXPECT_NE(f0Data, f1Data);
        f1Data[0] = 0x55667788u;

        // Previous frame's memory is still intact and readable!
        EXPECT_EQ(f0Data[0], 0x11223344u);
        EXPECT_EQ(f0Data[3], 0xAABBCCDDu);
        EXPECT_GT(FrameAlloc::GetArenaForSlot(slot0).GetAllocated(), 0u);

        // Advance to Frame N+2: wraps back to slot0 and resets it cleanly
        FrameAlloc::AdvanceFrame();
        EXPECT_EQ(FrameAlloc::GetCurrentRingSlot(), slot0);
        uint32_t* f2Data = static_cast<uint32_t*>(FrameAlloc::Alloc(sizeof(uint32_t) * 4));
        EXPECT_EQ(f2Data, f0Data); // Reused start of slot0!
        EXPECT_EQ(f1Data[0], 0x55667788u); // slot1 still intact!

        FrameAlloc::Shutdown();
    }

    TEST(LinearAllocator, FrameAllocTripleBufferedRingWrapsEveryThreeFrames) {
        FrameAlloc::Init(2048, /*ringCount=*/3);
        EXPECT_EQ(FrameAlloc::GetRingCount(), 3u);

        const size_t s0 = FrameAlloc::GetCurrentRingSlot();
        FrameAlloc::AdvanceFrame();
        const size_t s1 = FrameAlloc::GetCurrentRingSlot();
        FrameAlloc::AdvanceFrame();
        const size_t s2 = FrameAlloc::GetCurrentRingSlot();
        EXPECT_NE(s0, s1);
        EXPECT_NE(s1, s2);
        EXPECT_NE(s0, s2);

        FrameAlloc::AdvanceFrame();
        EXPECT_EQ(FrameAlloc::GetCurrentRingSlot(), s0);
        FrameAlloc::Shutdown();
    }

    TEST(LinearAllocator, ThreadLocalFastPathNoAtomics) {
        LinearAllocator allocator(512, /*allowChaining=*/true);
        allocator.SetThreadLocal(true);
        EXPECT_TRUE(allocator.IsThreadLocal());

        void* p1 = allocator.Allocate(128, kSimdAlign64);
        void* p2 = allocator.Allocate(512, kSimdAlign64); // triggers overflow
        ASSERT_NE(p1, nullptr);
        ASSERT_NE(p2, nullptr);
        EXPECT_EQ(allocator.GetAllocationCount(), 2u);
        EXPECT_EQ(allocator.GetAllocated(), 640u);
        EXPECT_EQ(allocator.GetOverflowPageCount(), 1u);

        allocator.Reset();
        EXPECT_EQ(allocator.GetAllocationCount(), 0u);
        EXPECT_EQ(allocator.GetAllocated(), 0u);
        EXPECT_EQ(allocator.Allocate(128, kSimdAlign64), p1);
    }

    TEST(PoolAllocatorTests, AllocFreeReuseAndMultiSlabGrowth) {
        struct PooledItem {
            int id = 0;
            int* dtorCounter = nullptr;
            PooledItem(int i, int* c) : id(i), dtorCounter(c) {}
            ~PooledItem() { if (dtorCounter) ++(*dtorCounter); }
        };

        int dtors = 0;
        PoolAllocator<PooledItem, 4> pool(/*allowGrow=*/true);
        EXPECT_EQ(pool.GetSlabCount(), 1u);
        EXPECT_EQ(pool.GetCapacity(), 4u);

        PooledItem* items[6]{};
        for (int i = 0; i < 6; ++i) {
            items[i] = pool.Alloc(i, &dtors);
            ASSERT_NE(items[i], nullptr);
            EXPECT_EQ(items[i]->id, i);
        }
        EXPECT_EQ(pool.GetSlabCount(), 2u);
        EXPECT_EQ(pool.GetLiveCount(), 6u);
        EXPECT_EQ(pool.GetPeakLiveCount(), 6u);

        PooledItem* freedPtr = items[2];
        pool.Free(items[2]);
        EXPECT_EQ(dtors, 1);
        EXPECT_EQ(pool.GetLiveCount(), 5u);

        PooledItem* reused = pool.Alloc(99, &dtors);
        EXPECT_EQ(reused, freedPtr); // O(1) free-list reuse
        EXPECT_EQ(reused->id, 99);

        for (int i = 0; i < 6; ++i) {
            if (i == 2) continue;
            pool.Free(items[i]);
        }
        pool.Free(reused);
        EXPECT_EQ(pool.GetLiveCount(), 0u);
        EXPECT_EQ(dtors, 7);
    }

    TEST(LinearAllocator, FrameAllocStatsTrackUsedPeakAndOverflow) {
        FrameAlloc::Init(1024, /*ringCount=*/2);
        FrameAlloc::ResetPeak();

        void* a = FrameAlloc::Alloc(512);
        void* b = FrameAlloc::Alloc(768); // forces overflow page
        ASSERT_NE(a, nullptr);
        ASSERT_NE(b, nullptr);

        const auto stats = FrameAlloc::GetStats();
        EXPECT_GE(stats.LastFrameUsedBytes, 1280u);
        EXPECT_GE(stats.PeakUsedBytes, 1280u);
        EXPECT_GE(stats.OverflowPageCount, 1u);
        EXPECT_EQ(stats.RingCount, 2u);
        EXPECT_GE(stats.ActiveArenaCount, 1u);

        FrameAlloc::ResetPeak();
        FrameAlloc::Shutdown();
    }

}